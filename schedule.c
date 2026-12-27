#include <ziran_value.h>

/* Both cancellation and expiry settle the same ZX delay. Drop the callback
 * immediately even when its reaction is already waiting in the job queue. */
static zx_value fire(zx_value state) {
  zx_value callback = zxv_get(state, zxv_number(0));
  if (zxv_is_closure(callback)) {
    zxv_set(state, zxv_number(0), zxv_undefined());
    zxv_call0(callback);
  }
  return zxv_undefined();
}

static zx_value cancel(zx_value state, zx_value arguments) {
  (void)arguments;
  zxv_set(state, zxv_number(0), zxv_undefined());
  zxv_awaitable_settle(zxv_get(state, zxv_number(1)), zxv_undefined(), 0);
  return zxv_undefined();
}

static zx_value schedule(zx_value context, zx_value arguments) {
  (void)context;
  zx_value callback = zxv_get(arguments, zxv_number(0));
  zx_value delay = zxv_get(arguments, zxv_number(1));
  if (!zxv_is_closure(callback) || !zxv_is_number(delay) ||
      !(zxv_as_number(delay) >= 0 && zxv_as_number(delay) <= 2147483647)) {
    zxv_throw(zxv_string("Expected a callback and a delay in [0, 2147483647] ms"));
  }
  zx_value timer = zxv_delay(delay);
  zx_value state = zxv_list(callback, timer);
  zxv_awaitable_react(timer, zxv_callback(fire), zxv_callback(fire), state);
  return zxv_bind(cancel, state);
}

static void zx_module_init(void) {
  zxv_type_source("export declare function schedule(callback: () => void, ms: number): "
                  "() => void;\n");
  zxv_export("schedule", zxv_bind(schedule, zxv_undefined()));
}
