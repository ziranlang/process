import { fileRequest, identity, fact } from "../system.c";

function request(input: any): any {
  const result = fileRequest(input);
  if (result.error) {
    throw Error(input.file + " failed: " + result.error.code);
  }
  return result.value;
}

export function main(): void {
  const dir = fact("environment").TMPDIR + "/process-path-test-" + identity(0)[1];
  request({ file: "mkdir", path: dir, mode: 448 });
  const path = dir + "/data";
  const copy = dir + "/second";
  const sym = dir + "/symbolic";
  try {
    const fd = request({ file: "open", path, flags: "wx" });
    request({ file: "fd:close", fd });
    request({ file: "truncate", path, length: 1024 });
    request({ file: "link", path, to: copy });
    request({ file: "symlink", path: "second", to: sym });
    request({ file: "utimens", path, mtime: 1234567890, mtimeNs: 500000000 });
    const info = request({ file: "stat", path: sym });
    if (
      info.size !== 1024 ||
      info.nlink !== 2 ||
      info.mtimeMs !== 1234567890500 ||
      request({ file: "readlink", path: sym }) !== "second"
    ) {
      throw Error("path identity or time changed");
    }
    request({ file: "remove", path: sym });
  } finally {
    request({ file: "rm", path: dir, recursive: true });
  }
}
