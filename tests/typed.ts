import {
  exit,
  readRegular,
  openRegularFile,
  readDescriptor,
  readInto,
  snapshot,
  privateDirectory,
  atomicWrite,
  temporaryDirectory,
  copyExclusive,
  renameNoReplace,
  tryFileLock,
  withExclusiveLock,
  createMutex,
  spawn,
  poll,
  runCapture
} from "../process";
import { childRequest } from "../system.c";
import { setTimeout } from "../timers-promises.c";

function check(ok: boolean, message: string): void {
  if (!ok) {
    throw new Error(message);
  }
}

async function rejects(operation: () => Promise<unknown>): Promise<void> {
  let failed = false;
  try {
    await operation();
  } catch {
    failed = true;
  }
  check(failed, "expected rejection");
}

function checkFork(): void {
  check(childRequest({ child: "fork\0extra" })[0] === 22, "truncated fork name");
  const bad = childRequest({ child: "fork", flags: 1 });
  check(bad[0] === 22 && bad[1] === 0, "unexpected fork flags accepted");
  const sibling = childRequest({ child: "fork" });
  check(sibling[0] === 0, "first fork failed");
  if (sibling[1] === 0) {
    exit(17);
  }
  const child = childRequest({ child: "fork" });
  check(child[0] === 0, "second fork failed");
  if (child[1] === 0) {
    const pid = sibling[1];
    const handle = childRequest({ child: "pidfd_open", pid, flags: 0 });
    const signal = childRequest({ child: "signal", target: pid, signal: 0 });
    const wait = childRequest({ child: "waitpid", pid: -1, options: 1 });
    exit(handle[0] === 10 && signal[0] === 3 && wait[0] === 10 ? 23 : 1);
  }
  const pid = child[1];
  check(
    childRequest({ child: "signal", target: pid, signal: 0 })[0] === 0,
    "fork signal"
  );
  const status = childRequest({ child: "wait4", pid, options: 0 });
  const first = childRequest({ child: "wait", pid: sibling[1] });
  check(
    status[0] === 0 && status[1] === pid && status[2] === 23 * 256,
    "fork isolation"
  );
  check(first[0] === 0 && first[1] === 17, "parent lost sibling");
  check(childRequest({ child: "wait", pid })[0] === 10, "double reap");
  check(
    childRequest({ child: "signal", target: pid, signal: 0 })[0] === 3,
    "stale PID"
  );
}

export async function exercise(
  root: string,
  executable: string,
  inputFd: number
): Promise<void> {
  checkFork();
  const input = new Uint8Array([9, 9, 9, 9, 9, 9]);
  const view = input.subarray(1, 5);
  check(readInto(inputFd, view, 1, 2) === 2, "partial descriptor read");
  check(
    input[0] === 9 &&
      input[1] === 9 &&
      input[2] === 0 &&
      input[3] === 255 &&
      input[4] === 9 &&
      input[5] === 9,
    "caller view range"
  );
  const tail = readDescriptor(inputFd, 1);
  check(tail.length === 1 && tail[0] === 0, "bounded descriptor leaves remainder");
  check(readInto(inputFd, view, 0, 4) === 0, "descriptor EOF");
  await rejects(async () => {
    readInto(inputFd, view, 3, 2);
  });
  await rejects(async () => {
    readInto(inputFd, view, -1, 1);
  });
  const directory = root + "/typed/private";
  privateDirectory(directory);
  check(snapshot(directory)?.mode === 448, "private mode");
  const path = directory + "/data";
  atomicWrite(path + ".empty", new Uint8Array(0), 0);
  check(readRegular(path + ".empty", 0)!.length === 0, "empty binary file");
  atomicWrite(path, new Uint8Array([9, 0, 255, 0, 8]).subarray(1, 4));
  const owned = readRegular(path, 3)!;
  check(owned.length === 3 && owned[0] === 0 && owned[1] === 255, "owned bytes/offset");
  owned.fill(42);
  check(readRegular(path, 3)![0] === 0, "read lifetime");
  const reader = openRegularFile(path);
  check(reader.snapshot().inode === snapshot(path)!.inode, "reader exact identity");
  const part = reader.read(1, 2);
  check(
    part.length === 2 && part[0] === 255 && part[1] === 0,
    "positioned reader bytes"
  );
  part.fill(0);
  check(
    reader.read(1, 1)[0] === 255 && reader.read(3, 2).length === 0,
    "reader ownership/EOF"
  );
  reader.close();
  reader.close();
  await rejects(async () => {
    reader.read(0, 1);
  });
  const changed = openRegularFile(path);
  atomicWrite(path, new Uint8Array([0, 255, 0]));
  await rejects(async () => {
    changed.read(0, 1);
  });
  changed.close();
  check(readRegular(directory + "/missing", 2) === null, "missing");
  await rejects(async () => {
    readRegular(path, 2);
  });
  await rejects(async () => {
    readRegular(directory, 100);
  });
  await rejects(async () => {
    atomicWrite(path, new Uint8Array([1, 2]), 1);
  });
  await rejects(async () => {
    atomicWrite(directory, new Uint8Array([1]));
  });
  check(readRegular(path, 3)!.length === 3, "failed write preserved");
  copyExclusive(path, path + ".copy", 3);
  await rejects(async () => {
    copyExclusive(path, path + ".copy", 3);
  });
  await rejects(async () => {
    renameNoReplace(path, path + ".copy");
  });
  renameNoReplace(path + ".copy", path + ".moved");
  check(readRegular(path + ".moved", 3)![1] === 255, "exclusive rename");
  const temporary = temporaryDirectory(directory, "fixture-");
  check(snapshot(temporary)?.kind === "directory", "temporary directory");
  const lockPath = directory + "/lease";
  const lease = tryFileLock(lockPath)!;
  check(tryFileLock(lockPath) === null, "exclusive file lease");
  lease.close();
  lease.close();
  await rejects(() =>
    withExclusiveLock(lockPath, async () => {
      check(tryFileLock(lockPath) === null, "lease before await");
      await setTimeout(10);
      check(tryFileLock(lockPath) === null, "lease after await");
      throw new Error("reject lease callback");
    })
  );
  const after = tryFileLock(lockPath)!;
  check(!!after, "release after rejection");
  after.close();
  const order: number[] = [];
  const first = withExclusiveLock(lockPath, async () => {
    order.push(1);
    await setTimeout(15);
    order.push(2);
  });
  const second = withExclusiveLock(lockPath, async () => {
    order.push(3);
  });
  await Promise.all([first, second]);
  check(order.join(",") === "1,2,3", "async serialization");
  const mutex = createMutex(),
    guard = mutex.acquire();
  let reentrantFailed = false;
  try {
    mutex.acquire();
  } catch {
    reentrantFailed = true;
  }
  check(reentrantFailed, "synchronous mutex rejects self-deadlock");
  guard.close();
  guard.close();
  mutex.acquire().close();
  const options = {
    timeoutMs: 1000,
    outputLimit: 1024,
    environment: { ZX_PROCESS_TEST: "owned value" },
    unsetEnvironment: ["ZX_PROCESS_REMOVE"]
  };
  const pid = spawn(executable, ["--nonzero"]);
  check(pid > 0, "spawn helper");
  let status = poll(pid);
  while (status === -1) {
    await setTimeout(5);
    status = poll(pid);
  }
  check(status === 7 && poll(pid) === -2, "poll and reap once");
  const cancelled = runCapture(["/does-not-exist"], {
    ...options,
    cancelled: () => true
  });
  let message = "";
  try {
    await cancelled;
  } catch (error) {
    message = (error as Error).message;
  }
  check(message === "Process cancelled", "reject before starting child");
  const result = await runCapture(
    [executable, "--echo", "", "a\n;b", "unicode-😀"],
    options
  );
  check(
    result.code === 0 && result.output[0] === 0 && result.output[1] === 97,
    "argv exact bytes"
  );
  const env = await runCapture([executable, "--environment"], options);
  check(env.code === 0 && env.output[0] === 111, "owned environment");
  const executableDirectory = executable.slice(0, executable.lastIndexOf("/"));
  const searched = await runCapture(["process-focused", "--nonzero"], {
    ...options,
    environment: { PATH: executableDirectory }
  });
  check(searched.code === 7, "explicit PATH environment");
  await rejects(() => runCapture([root + "/executable-text"], options));
  const nonzero = await runCapture([executable, "--nonzero"], options);
  check(nonzero.code === 7, "nonzero exit status");
  await rejects(() => runCapture(["/does-not-exist/zx-helper"], options));
  await rejects(() =>
    runCapture([executable, "--overflow"], { ...options, outputLimit: 16 })
  );
  await rejects(() =>
    runCapture([executable, "--hang"], { ...options, timeoutMs: 25 })
  );
  let checks = 0;
  await rejects(() =>
    runCapture([executable, "--hang"], { ...options, cancelled: () => ++checks > 3 })
  );
  check(checks > 3, "cancel after async yield");
  let callbackCalls = 0;
  await rejects(() =>
    runCapture([executable, "--hang"], {
      ...options,
      cancelled: () => {
        if (++callbackCalls > 2) {
          throw new Error("cancel callback failed");
        }
        return false;
      }
    })
  );
  await rejects(() => runCapture([executable, "bad\0argument"], options));
}
