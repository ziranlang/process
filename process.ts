// Typed process bindings. argv/env/exePath are read-only host facts;
// spawn/poll drive short-lived helper children such as the Workbook
// off-thread ODS writer.

import { native } from "ziran";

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
export const writeNewText: (path: string, text: string) => boolean = native("process.writeNewText");
/** Blocks a headless process for 0..60000 milliseconds. */
export const sleep: (milliseconds: number) => boolean = native("process.sleep");
