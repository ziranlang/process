import { environment, fact, identity, pageSize, fileRequest } from "../system.c";

export function main(): void {
  const ids = identity(0);
  if (ids[0] !== 0 || ids[1] !== fact("pid") || !(pageSize() > 0)) {
    throw Error("inconsistent process information");
  }
  const cwd = fact("cwd");
  const result = fileRequest({ file: "realpath", path: "." });
  if (!cwd || result.value !== cwd || environment().length % 2 !== 0) {
    throw Error("invalid working directory or environment");
  }
}
