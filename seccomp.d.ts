// Generated from the ZX01 image descriptor table.
export interface Rule {
  call: number;
  tests?: Test[];
}

export interface Test {
  argument: number;
  compare: "==" | "!=" | "<" | "<=" | ">" | ">=" | "&";
  value: number;
  mask?: number;
  wide?: boolean;
}

export type Action = "allow" | "kill" | number;

export declare function filter(
  arg0: "x86_64" | "aarch64" | "riscv64",
  arg1: Rule[],
  arg2: Action,
  arg3: Action,
  arg4?: boolean
): Uint8Array;
