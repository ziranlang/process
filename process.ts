// Typed process bindings. argv/env/exePath are read-only host facts;
// spawn/poll drive short-lived helper children such as the Workbook
// off-thread ODS writer.

import { native } from "ziran";
import { setTimeout } from "./timers-promises.c";

const argvBinding = native("process.argv") as () => string[];
const exePathBinding = native("process.exePath") as () => string | null;
const envExactBinding = native("process.env") as (name: string) => string | null;
const envBinding = native("process.envValue") as (name: string) => string | null;
const spawnBinding = native("process.spawn") as (
  path: string,
  args: string[]
) => number;
const pollBinding = native("process.poll") as (pid: number) => number;
const waitBinding = native("process.wait") as (pid: number) => number;
const exitBinding = native("process.exit") as (status: number) => void;
const readInputBinding = native("process.readInput") as (
  maxBytes: number
) => string | undefined;
const readTextBinding = native("process.readText") as (
  path: string,
  maxBytes: number
) => string | null | undefined;
const writeErrorBinding = native("process.writeError") as (text: string) => boolean;
const readSecretBinding = native("process.readSecret") as (
  prompt: string
) => string | null;
const accessBinding = native("process.accessOk") as (path: string) => boolean;
const mkdirBinding = native("process.mkdirOk") as (path: string) => boolean;
const unlinkBinding = native("process.unlinkOk") as (path: string) => boolean;
const renameBinding = native("process.renameOk") as (
  from: string,
  to: string
) => boolean;

/** The process argument words, including argv[0]. */
export function argv(): string[] {
  return argvBinding();
}

/** The running executable path, or null when unavailable. */
export function exePath(): string | null {
  return exePathBinding();
}

/** One environment variable, or null when unset or empty. */
export function env(name: string): string | null {
  return envBinding(name);
}

/** One environment variable as set, including an empty value, or null when unset. */
export function envExact(name: string): string | null {
  return envExactBinding(name);
}

/** Replaces the current process image in a forked child; returns the pid,
    or -1 when the fork failed. The child exits 127 when exec fails. */
export function spawn(path: string, args: string[]): number {
  return spawnBinding(path, args);
}

/** -1 running, -2 already reaped, -3 error, otherwise the exit status
    (128 plus the signal number when killed). */
export function poll(pid: number): number {
  return pollBinding(pid);
}

/** Like poll, but blocks until the child exits. */
export function wait(pid: number): number {
  return waitBinding(pid);
}

/** Ends the process with the given status. */
export function exit(status: number): void {
  exitBinding(status);
}
/** Whether the path exists. */
export function access(path: string): boolean {
  return accessBinding(path);
}

/** Creates one directory; false when it already exists or fails. */
export function mkdir(path: string): boolean {
  return mkdirBinding(path);
}

/** Removes a file; false when it failed. */
export function unlink(path: string): boolean {
  return unlinkBinding(path);
}

/** Renames a file; false when it failed. */
export function rename(from: string, to: string): boolean {
  return renameBinding(from, to);
}

export function readSecret(prompt: string): string | null {
  return readSecretBinding(prompt);
}

export function writeError(text: string): boolean {
  return writeErrorBinding(text);
}

export function readText(path: string, maxBytes: number): string | null | undefined {
  return readTextBinding(path, maxBytes);
}

export function readInput(maxBytes: number): string | undefined {
  return readInputBinding(maxBytes);
}

/** Creates a new 0600 regular file, writes UTF-8 text (up to 16 MiB), and
 * fsyncs before closing. Refuses existing paths; removes partial new files. */
export const writeNewText: (path: string, text: string) => boolean =
  native("process.writeNewText");
/** Blocks a headless process for 0..60000 milliseconds. */
export const sleep: (milliseconds: number) => boolean = native("process.sleep");

/** Owned regular-file bytes, or null only for ENOENT. Exact EOF and stable
 * identity/size/nanosecond metadata are checked. Max 16 MiB; nofollow by default. */
export const readRegular: (
  path: string,
  maximumBytes: number,
  followLinks?: boolean
) => Uint8Array | null = native("process.readRegular");
/** Bounded binary descriptor read through EOF; retains caller ownership of fd. */
export const readDescriptor: (fd: number, maximumBytes: number) => Uint8Array = native(
  "process.readDescriptor"
);
/** One partial binary read; EOF returns zero. Retains fd, retries EINTR, and
 * writes only buffer[offset..offset+length). No read-ahead or framing. */
export const readInto: (
  fd: number,
  buffer: Uint8Array,
  offset: number,
  length: number
) => number = native("process.readInto");

export interface FileSnapshot {
  device: string;
  inode: string;
  modified: string;
  changed: string;
  size: number;
  mode: number;
  kind: "file" | "directory" | "symlink" | "other";
}
/** Owned descriptor, with bounded positioned reads and exact change detection. */
export interface RegularFile {
  snapshot(): FileSnapshot;
  read(offset: number, maximumBytes: number): Uint8Array;
  close(): void;
}
/** No-follow by default. Reads are at most 64 KiB and fail/close on mutation. */
export const openRegularFile: (path: string, followLinks?: boolean) => RegularFile =
  native("process.openRegularFile");
/** IDs and signed nanosecond timestamps are exact decimal strings. */
export const snapshot: (path: string, followLinks?: boolean) => FileSnapshot | null =
  native("process.snapshot");
export const executable: (path: string) => boolean = native("process.executable");
/** Creates missing components without following links; final mode is 0700. */
export const privateDirectory: (path: string) => void = native(
  "process.privateDirectory"
);
/** Stage at 0600, fsync file, rename in parent, then fsync parent. */
export const atomicWrite: (
  path: string,
  bytes: Uint8Array,
  maximumBytes?: number
) => void = native("process.atomicWrite");
export const temporaryDirectory: (parent: string, prefix: string) => string = native(
  "process.temporaryDirectory"
);
export const renameNoReplace: (source: string, target: string) => void = native(
  "process.renameNoReplace"
);
/** Stream a stable regular source of exactly expectedBytes into a new 0600 file. */
export const copyExclusive: (
  source: string,
  target: string,
  expectedBytes: number
) => void = native("process.copyExclusive");

export interface Lease {
  close(): void;
}

export const tryFileLock: (path: string) => Lease | null =
  native("process.tryFileLock");
/** Share one mutex instance across synchronous callers. Do not await while held. */
export const createMutex: () => { acquire(): Lease } = native("process.createMutex");
/** Wait asynchronously; retain the OS lease until the callback settles. */
export async function withExclusiveLock<T>(
  path: string,
  operation: () => Promise<T>
): Promise<T> {
  let lease = tryFileLock(path);
  while (!lease) {
    await setTimeout(5);
    lease = tryFileLock(path);
  }
  const held = lease as Lease;
  try {
    return await operation();
  } finally {
    held.close();
  }
}

export interface CaptureOptions {
  timeoutMs: number;
  outputLimit: number;
  unsetEnvironment?: string[];
  environment?: Record<string, string>;
  cancelled?: () => boolean;
}

export interface CaptureResult {
  code: number;
  output: Uint8Array;
}

export interface Capture {
  poll(): CaptureResult | null;
  cancel(): void;
  close(): void;
}
/** Owned argv/environment/stdout, no shell. Poll enforces the monotonic deadline.
 * close/cancel kill the process group and reap its direct child; both idempotent. */
export const startCapture: (argv: string[], options: CaptureOptions) => Capture =
  native("process.startCapture");

export async function runCapture(
  argv: string[],
  options: CaptureOptions
): Promise<CaptureResult> {
  if (options.cancelled?.()) {
    throw new Error("Process cancelled");
  }
  const child = startCapture(argv, options);
  try {
    for (;;) {
      if (options.cancelled?.()) {
        throw new Error("Process cancelled");
      }
      const result = child.poll();
      if (result) {
        if (options.cancelled?.()) {
          throw new Error("Process cancelled");
        }
        return result;
      }
      await setTimeout(5);
    }
  } finally {
    child.close();
  }
}
