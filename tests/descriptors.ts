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
  const handle = childRequest({ child: "pidfd_open", pid: child[1], flags: 0 });
  if (handle[0] || typeof handle[1] === "number") {
    throw Error("expected an opaque child handle");
  }
  const closed = childRequest({ child: "pidfd_close", handle: handle[1] });
  const closedAgain = childRequest({ child: "pidfd_close", handle: handle[1] });
  const forged = childRequest({
    child: "poll",
    seconds: 0,
    nanos: 0,
    items: [{ handle: 1, end: -1, events: 1 }]
  });
  if (closed[0] || closedAgain[0] !== 9 || forged[0] !== 9) {
    throw Error("invalid process handle accepted");
  }
  const waited = childRequest({ child: "wait", pid: child[1] });
  if (waited[0] || waited[1] !== 1) {
    throw Error("incorrect exit status");
  }
  for (const target of [0, -1, -2147483648, child[1], -child[1]]) {
    const rejected = childRequest({ child: "signal", target, signal: 0 });
    if (rejected[0] !== (target === child[1] || target === -child[1] ? 3 : 22)) {
      throw Error("unsafe or stale signal target accepted");
    }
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
