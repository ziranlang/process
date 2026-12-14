#include <ziran_value.h>

static zx_value return_value(zx_value value, zx_value arguments) {
  (void)arguments;
  return value;
}

static zx_value timeout(zx_value context, zx_value arguments) {
  (void)context;
  zx_value input = zxv_get(arguments, zxv_number(0));
  double ms = zxv_is_number(input) ? zxv_as_number(input) : 1;
  int delay = ms >= 1 && ms <= 2147483647 ? (int)ms : 1;
  zx_value promise = zxv_delay(zxv_number(delay));
  if (zxv_length(arguments) < 2) {
    return promise;
  }
  zx_value value = zxv_get(arguments, zxv_number(1));
  return zxv_method1(promise, "then", zxv_bind(return_value, value));
}

static void zx_module_init(void) {
  zxv_export("setTimeout", zxv_bind(timeout, zxv_undefined()),
             "{ (delay?: number): Promise<void>; <T>(delay: number, value: T): "
             "Promise<Awaited<T>> }");
}
