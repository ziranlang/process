// Typed process bindings. argv/env/exePath are read-only host facts;
// spawn/poll drive short-lived helper children such as the Workbook
// off-thread ODS writer.

const argvBinding = native("process.argv") as () => unknown;
const exePathBinding = native("process.exePath") as () => unknown;
const envBinding = native("process.env") as (name: string) => unknown;
const spawnBinding = native("process.spawn") as (
  path: string,
  args: string[]
) => unknown;
const pollBinding = native("process.poll") as (pid: number) => unknown;
const waitBinding = native("process.wait") as (pid: number) => unknown;
const exitBinding = native("process.exit") as (status: number) => unknown;
const accessBinding = native("process.access") as (path: string) => unknown;
const mkdirBinding = native("process.mkdir") as (path: string) => unknown;
const unlinkBinding = native("process.unlink") as (path: string) => unknown;
const renameBinding = native("process.rename") as (from: string, to: string) => unknown;

/** The process argument words, including argv[0]. */
export function argv(): string[] {
  return (argvBinding() as string[]) || [];
}

/** The running executable path, or null when unavailable. */
export function exePath(): string | null {
  return (exePathBinding() as string | null) || null;
}

/** One environment variable, or null when unset. */
export function env(name: string): string | null {
  return (envBinding(name) as string | null) || null;
}

/** Replaces the current process image in a forked child; returns the pid,
    or -1 when the fork failed. The child exits 127 when exec fails. */
export function spawn(path: string, args: string[]): number {
  return (spawnBinding(path, args) as number) ?? -1;
}

/** -1 running, -2 already reaped, -3 error, otherwise the exit status
    (128 plus the signal number when killed). */
export function poll(pid: number): number {
  return (pollBinding(pid) as number) ?? -3;
}

/** Like poll, but blocks until the child exits. */
export function wait(pid: number): number {
  return (waitBinding(pid) as number) ?? -3;
}

/** Ends the process with the given status. */
export function exit(status: number): void {
  exitBinding(status);
}
/** Whether the path exists. */
export function access(path: string): boolean {
  return (accessBinding(path) as number) === 0;
}

/** Creates one directory; false when it already exists or fails. */
export function mkdir(path: string): boolean {
  return (mkdirBinding(path) as number) === 0;
}

/** Removes a file; false when it failed. */
export function unlink(path: string): boolean {
  return (unlinkBinding(path) as number) === 0;
}

/** Renames a file; false when it failed. */
export function rename(from: string, to: string): boolean {
  return (renameBinding(from, to) as number) === 0;
}
