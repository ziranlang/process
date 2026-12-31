#include <zx.h>

static Value spawn(Value path, Value args) {
  return zxv_call2(zxv_native("process.spawn"), path, args);
}

static Value poll(Value pid) {
  return zxv_call1(zxv_native("process.poll"), pid);
}

static void check_cancelled(Value options) {
  Value callback = zx_get(options, "cancelled");
  if (!zxv_equal(callback, zx_null()) && !zxv_equal(callback, zxv_undefined()) &&
      zx_truth(zx_method(options, "cancelled"))) {
    zxv_throw(zxv_error(zx("Process cancelled")));
  }
}

static Value resume(Value state);

/* Protect the first call and every timer turn alike. Only a pending poll
 * transfers ownership of the child to another turn. */
static Value step(Value state, Value arguments) {
  (void)arguments;
  Value options = zx_get(state, "options");
  Value child = zx_get(state, "child");
  if (!zx_truth(child)) {
    check_cancelled(options);
    child = zxv_call2(zxv_native("process.startCapture"), zx_get(state, "argv"), options);
    zxv_set(state, zx("child"), child);
  }
  check_cancelled(options);
  Value result = zx_method(child, "poll");
  if (zx_truth(result)) {
    check_cancelled(options);
  } else {
    Value timer = zxv_delay(zx(5));
    zxv_awaitable_react(timer, zxv_callback(resume), zxv_callback(resume), state);
  }
  return result;
}

static Value resume(Value state) {
  Value outcome = zxv_protect(zxv_bind(step, state));
  if (zx_truth(zx_get(outcome, 0)) && !zx_truth(zx_get(outcome, 1))) {
    return zxv_undefined();
  }
  Value child = zx_get(state, "child");
  if (zx_truth(child)) {
    Value closed = zxv_protect(zx_get(child, "close"));
    if (!zx_truth(zx_get(closed, 0))) {
      outcome = closed;
    }
  }
  zxv_awaitable_settle(zx_get(state, "promise"), zx_get(outcome, 1),
                       !zx_truth(zx_get(outcome, 0)));
  return zxv_undefined();
}

static Value runCapture(Value argv, Value options) {
  Value promise = zxv_awaitable_new();
  resume(zx_props("promise", promise, "argv", argv, "options", options));
  return promise;
}

static void zx_module_init(void) {
  zxv_type_source(
      "export declare function spawn(path: string, args: string[]): number;\n"
      "export declare function poll(pid: number): number;\n"
      "export declare function runCapture(argv: string[], options: { timeoutMs: number; "
      "outputLimit: number; unsetEnvironment?: string[]; environment?: Record<string, "
      "string>; cancelled?: () => boolean }): Promise<{ code: number; output: Uint8Array }>;\n");
  zxv_export("spawn", zxv_callback(spawn));
  zxv_export("poll", zxv_callback(poll));
  zxv_export("runCapture", zxv_callback(runCapture));
}
