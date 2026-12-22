// Generated from the ZX01 image descriptor table.
export type AsyncLocalStorage<T> = {
  getStore: () => T | undefined;
  run: (<R>(arg0: T, arg1: () => R) => R) &
    (<R, A>(arg0: T, arg1: (arg0: A) => R, arg2: A) => R) &
    (<R, A, B>(arg0: T, arg1: (arg0: A, arg1: B) => R, arg2: A, arg3: B) => R) &
    (<R, A, B, C>(
      arg0: T,
      arg1: (arg0: A, arg1: B, arg2: C) => R,
      arg2: A,
      arg3: B,
      arg4: C
    ) => R) &
    (<R, A extends unknown[]>(arg0: T, arg1: (...arg0: A) => R, ...arg2: A) => R);
};
export declare const AsyncLocalStorage: { new <T>(): AsyncLocalStorage<T> };
