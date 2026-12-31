import type { CaptureOptions, CaptureResult } from "./process";

/** Returns a child pid or -1 on fork failure. Failed exec exits with 127. */
export declare function spawn(path: string, args: string[]): number;
/** -1 running, -2 reaped, -3 error, otherwise exit status or 128 + signal. */
export declare function poll(pid: number): number;
export declare function runCapture(
  argv: string[],
  options: CaptureOptions
): Promise<CaptureResult>;
