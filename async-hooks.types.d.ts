export interface AsyncLocalStorage<T> {
  getStore(): T | undefined;
  run<R>(store: T, callback: () => R): R;
  run<R, A>(store: T, callback: (a: A) => R, a: A): R;
  run<R, A, B>(store: T, callback: (a: A, b: B) => R, a: A, b: B): R;
  run<R, A, B, C>(store: T, callback: (a: A, b: B, c: C) => R, a: A, b: B, c: C): R;
  run<R, A extends unknown[]>(store: T, callback: (...args: A) => R, ...args: A): R;
}
