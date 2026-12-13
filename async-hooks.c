#include <ziran_value.h>

static zx_value get_store(zx_value key, zx_value arguments) {
  (void)arguments;
  return zxv_async_get(key);
}

static zx_value run(zx_value key, zx_value arguments) {
  zx_value store = zxv_get(arguments, zxv_number(0));
  zx_value callback = zxv_get(arguments, zxv_number(1));
  return zxv_async_run(key, store, callback,
                       zxv_method1(arguments, "slice", zxv_number(2)));
}

static zx_value storage(void) {
  zx_value key = zxv_object();
  return zxv_record("getStore", zxv_bind(get_store, key), "run", zxv_bind(run, key));
}

static void zx_module_init(void) {
  zxv_types("./async-hooks.types.d.ts");
  zxv_export("AsyncLocalStorage", zxv_callback(storage),
             "{ new <T>(): AsyncLocalStorage<T> }");
}
