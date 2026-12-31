// Generated from the ZX01 image descriptor table.
export declare function runCapture(
  arg0: string[],
  arg1: {
    timeoutMs: number;
    outputLimit: number;
    unsetEnvironment?: string[];
    environment?: Record<string, string>;
    cancelled?: () => boolean;
  }
): Promise<{ code: number; output: Uint8Array }>;

export declare function poll(arg0: number): number;

export declare function spawn(arg0: string, arg1: string[]): number;
