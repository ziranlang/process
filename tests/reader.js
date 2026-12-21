import { openRegularFile } from "../process";

export function main() {
  const file = openRegularFile("README.md");
  try {
    const bytes = file.read(2, 2);
    if (
      bytes.length !== 2 ||
      bytes[0] !== 112 ||
      bytes[1] !== 114 ||
      file.snapshot().size < 2
    ) {
      throw new Error("JavaScript regular-file reader");
    }
  } finally {
    file.close();
    file.close();
  }
  print("PASS: JavaScript owned regular-file reader");
}
