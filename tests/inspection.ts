import { collect, cpuCount, heapBytes, platform, retain } from "../inspection.c";

export function main(): void {
  const x = { value: 42 };
  collect();
  if (platform() !== "linux") {
    throw Error("expected the Linux inspection host");
  }
  if (!(cpuCount() > 0) || !(heapBytes() > 0) || retain(x) !== x) {
    throw Error("invalid process measurements");
  }
}
