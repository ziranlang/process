import { zx_node_console, zx_node_process } from "./node.c";

/** Fields that failed system operations add to an error. */
export namespace NodeJS {
  export interface ErrnoException extends Error {
    errno?: number;
    code?: string;
    path?: string;
    syscall?: string;
  }
}

export interface Output {
  write(text: string): boolean;
}

export interface Process {
  argv: string[];
  env: Record<string, string | undefined>;
  exitCode: number | undefined;
  execPath: string;
  pid: number;
  stdout: Output;
  stderr: Output;
  exit(code?: number): never;
}

export interface Console {
  log(...values: unknown[]): void;
  info(...values: unknown[]): void;
  debug(...values: unknown[]): void;
  warn(...values: unknown[]): void;
  error(...values: unknown[]): void;
}

export const process = zx_node_process() as Process;
export const console = zx_node_console() as Console;
