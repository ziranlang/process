// Generated from the ZX01 image descriptor table.
export interface Size {
  columns: number;
  rows: number;
}

export declare function write(arg0: string): boolean;

export declare function read(arg0: number): string | null;

export declare function size(): Size | null;

export declare function close(): void;

export declare function open(arg0?: string): boolean;
