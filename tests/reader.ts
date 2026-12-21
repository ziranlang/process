import {
  atomicWrite,
  openRegularFile,
  snapshot,
  temporaryDirectory,
  unlink
} from "../process";
import { rmSync } from "../fs";

function check(ok: boolean): void {
  if (!ok) {
    throw new Error("owned regular-file reader");
  }
}

export function exercise(): void {
  const directory = temporaryDirectory("build", ".reader-");
  const path = directory + "/bytes";
  try {
    atomicWrite(path, new Uint8Array([0, 255, 17, 0]));
    const reader = openRegularFile(path);
    try {
      const before = snapshot(path)!;
      check(
        reader.snapshot().inode === before.inode &&
          reader.snapshot().modified === before.modified
      );
      const part = reader.read(1, 2);
      check(part.length === 2 && part[0] === 255 && part[1] === 17);
      part.fill(42);
      check(reader.read(1, 1)[0] === 255 && reader.read(4, 1).length === 0);
    } finally {
      reader.close();
      reader.close();
    }
    let rejected = false;
    try {
      reader.read(0, 1);
    } catch {
      rejected = true;
    }
    check(rejected);
  } finally {
    unlink(path);
    rmSync(directory, { recursive: true });
  }
  print("PASS: owned regular-file reader");
}

export function main(): void {
  exercise();
}
