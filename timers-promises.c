#include <ziran_value.h>

static zx_value settle(zx_value pair) {
  zxv_awaitable_settle(zxv_get(pair, zxv_number(0)), zxv_get(pair, zxv_number(1)), 0);
  return zxv_undefined();
}

static zx_value timeout(zx_value context, zx_value arguments) {
  (void)context;
  zx_value input = zxv_get(arguments, zxv_number(0));
  double ms = zxv_is_number(input) ? zxv_as_number(input) : 1;
  int delay = ms >= 1 && ms <= 2147483647 ? (int)ms : 1;
  zx_value elapsed = zxv_delay(zxv_number(delay));
  if (zxv_length(arguments) < 2) {
    return elapsed;
  }
  zx_value result = zxv_awaitable_new(), value = zxv_get(arguments, zxv_number(1));
  zxv_awaitable_react(elapsed, zxv_callback(settle), zxv_callback(settle),
                      zxv_list(result, value));
  return result;
}

static void zx_module_init(void) {
  zxv_type_source("export declare const setTimeout: { (delay?: number): Promise<void>; "
                  "<T>(delay: number, value: T): Promise<Awaited<T>>; };\n");
  zxv_export("setTimeout", zxv_bind(timeout, zxv_undefined()));
}
