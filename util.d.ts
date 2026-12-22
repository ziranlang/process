// Generated from the ZX01 image descriptor table.
export declare function isDeepStrictEqual(arg0: unknown, arg1: unknown): boolean;

export declare const promisify: (<T>(arg0: { __promisify__: T }) => T) &
  (<R>(arg0: (arg0: (arg0: any, arg1: R) => void) => void) => () => Promise<R>) &
  (<A, R>(
    arg0: (arg0: A, arg1: (arg0: any, arg1: R) => void) => void
  ) => (arg0: A) => Promise<R>) &
  (<A, B, R>(
    arg0: (arg0: A, arg1: B, arg2: (arg0: any, arg1: R) => void) => void
  ) => (arg0: A, arg1: B) => Promise<R>) &
  (<A, B, C, R>(
    arg0: (arg0: A, arg1: B, arg2: C, arg3: (arg0: any, arg1: R) => void) => void
  ) => (arg0: A, arg1: B, arg2: C) => Promise<R>) &
  (<A, B, C, D, R>(
    arg0: (
      arg0: A,
      arg1: B,
      arg2: C,
      arg3: D,
      arg4: (arg0: any, arg1: R) => void
    ) => void
  ) => (arg0: A, arg1: B, arg2: C, arg3: D) => Promise<R>);
