import { readByte, writeBytes } from "../streams.c";

export function main(): void {
  const input: number[] = [];
  for (let c = readByte(); c !== -1; c = readByte()) {
    input.push(c);
  }
  if (writeBytes(input, 1) !== input.length) {
    throw Error("short write");
  }
}
