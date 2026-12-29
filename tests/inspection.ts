import { collect, cpuCount, heapBytes, retain } from "../inspection.c";

export function main(): void {
  const x = { value: 42 };
  collect();
  if (!(cpuCount() > 0) || !(heapBytes() > 0) || retain(x) !== x) {
    throw Error("invalid process measurements");
  }
}
