// Generated from the ZX01 image descriptor table.
export interface WalkOptions {
  depth?: number;
  folders?: number;
  entries?: number;
  followLinks?: boolean;
  skipHidden?: boolean;
}

export interface Walk {
  entries: Entry[];
  problems: Problem[];
  truncated: boolean;
}

export interface Entry {
  path: string;
  folder: boolean;
}

export interface Problem {
  path: string;
  message: string;
}

export declare function resolve(arg0: string): string;

export declare function copy(
  arg0: string,
  arg1: string,
  arg2?: { recursive?: boolean }
): void;

export declare function walk(arg0: string, arg1?: WalkOptions): Walk;
