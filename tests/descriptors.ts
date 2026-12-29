import { fileRequest, childRequest } from "../system.c";

export function main(): void {
  const root = fileRequest({ file: "open", path: "modules", flags: 65536 }).value;
  const a = fileRequest({ file: "beneath", fd: root, path: "process/README.md" });
  const b = fileRequest({ file: "beneath", fd: root, path: "../README.md" });
  if (a.error || !b.error) {
    throw Error("incorrect directory boundary");
  }
  const pipe = fileRequest({ file: "pipe" }).value;
  fileRequest({ file: "fd:write", fd: pipe[1], data: [65, 0, 255], length: 3 });
  const data = fileRequest({ file: "fd:read", fd: pipe[0], length: 3 }).value;
  if (data[0] !== 65 || data[1] !== 0 || data[2] !== 255) {
    throw Error("incorrect pipe bytes");
  }
  for (const fd of [root, a.value, pipe[0], pipe[1]]) {
    fileRequest({ file: "fd:close", fd });
  }
  const child = childRequest({
    child: "start",
    path: "/bin/false",
    args: ["false"],
    env: [],
    cwd: ""
  });
  if (child[0] || child[1] <= 0) {
    throw Error("spawn failed");
  }
  const waited = childRequest({ child: "wait", pid: child[1] });
  if (waited[0] || waited[1] !== 1) {
    throw Error("incorrect exit status");
  }
  // A numeric source outside the three standard channels must never
  // resolve to a runner descriptor, even when it is open in the host.
  const denied = childRequest({
    child: "spawn",
    path: "/bin/true",
    args: ["true"],
    env: [],
    slots: [{ fd: 1, source: 42, flags: 0, cloexec: 0 }],
    actions: [],
    flags: 0,
    group: 0,
    policy: 0,
    priority: 0
  });
  if (denied[0] !== 9 || denied.length !== 1) {
    throw Error("accepted an ambient descriptor");
  }
}
