#include <ziran_value.h>

/* The subset of node:util that turns callback functions into promises and
   compares data. Both run in portable ZX without a host service. */
static zx_value text(const char *value) {
  return zxv_string(value);
}

static int is_function(zx_value value) {
  return zxv_equal(zxv_typeof(value), text("function"));
}

static int is_object(zx_value value) {
  return !zxv_equal(value, zxv_null()) && zxv_equal(zxv_typeof(value), text("object"));
}

/* A truthy first callback argument rejects. Otherwise the second resolves. */
static zx_value settle(zx_value result, zx_value arguments) {
  zx_value error = zxv_get(arguments, zxv_number(0));
  if (zxv_truth(error)) {
    zxv_awaitable_settle(result, error, 1);
  } else {
    /* The value can be a promise or another object with "then". */
    zxv_call2(zxv_import("ziran/javascript/promise.c", "resolve"), result,
              zxv_get(arguments, zxv_number(1)));
  }
  return zxv_undefined();
}

static zx_value invoke(zx_value call, zx_value arguments) {
  (void)arguments;
  return zxv_call(zxv_get(call, zxv_number(0)), zxv_get(call, zxv_number(1)));
}

/* An exception thrown before the callback runs rejects the promise. */
static zx_value promised(zx_value original, zx_value arguments) {
  zx_value result = zxv_awaitable_new();
  zx_value all = zxv_method0(arguments, "slice");
  zxv_method1(all, "push", zxv_bind(settle, result));
  zx_value outcome = zxv_protect(zxv_bind(invoke, zxv_list(original, all)));
  if (!zxv_truth(zxv_get(outcome, zxv_number(0)))) {
    zxv_awaitable_settle(result, zxv_get(outcome, zxv_number(1)), 1);
  }
  return result;
}

/* A function can supply its own promise form as a __promisify__ member. */
static zx_value promisify(zx_value original) {
  if (!is_function(original)) {
    zxv_throw(zxv_error(text("The \"original\" argument must be of type function")));
  }
  zx_value custom = zxv_get(original, text("__promisify__"));
  if (is_function(custom)) {
    return custom;
  }
  return zxv_bind(promised, original);
}

/* Object.is: NaN equals itself and the two zeroes differ. */
static int same_value(zx_value a, zx_value b) {
  if (zxv_is_number(a) && zxv_is_number(b)) {
    double x = zxv_as_number(a), y = zxv_as_number(b);
    if (x != x || y != y) {
      return x != x && y != y;
    }
    if (x == 0 && y == 0) {
      return (1 / x > 0) == (1 / y > 0);
    }
    return x == y;
  }
  return zxv_equal(a, b);
}

static int visited(zx_value seen, zx_value a, zx_value b) {
  for (double i = 0; i < zxv_length(seen); i++) {
    zx_value pair = zxv_get(seen, zxv_number(i));
    if (zxv_equal(zxv_get(pair, zxv_number(0)), a) &&
        zxv_equal(zxv_get(pair, zxv_number(1)), b)) {
      return 1;
    }
  }
  return 0;
}

/* Arrays, plain objects and dates compare by content. A pair already being
   compared is equal so far, which ends cycles. */
static int deep_equal(zx_value a, zx_value b, zx_value seen) {
  if (same_value(a, b)) {
    return 1;
  }
  if (!is_object(a) || !is_object(b) || zxv_is_array(a) != zxv_is_array(b)) {
    return 0;
  }
  int a_date = is_function(zxv_get(a, text("getTime")));
  int b_date = is_function(zxv_get(b, text("getTime")));
  if (a_date || b_date) {
    return a_date && b_date &&
           same_value(zxv_method0(a, "getTime"), zxv_method0(b, "getTime"));
  }
  if (visited(seen, a, b)) {
    return 1;
  }
  zxv_method1(seen, "push", zxv_list(a, b));
  if (zxv_is_array(a) && zxv_length(a) != zxv_length(b)) {
    return 0;
  }
  zx_value keys = zxv_keys(a), other = zxv_keys(b);
  if (zxv_length(keys) != zxv_length(other)) {
    return 0;
  }
  for (double i = 0; i < zxv_length(keys); i++) {
    zx_value key = zxv_get(keys, zxv_number(i));
    if (!zxv_truth(zxv_method1(other, "includes", key)) ||
        !deep_equal(zxv_get(a, key), zxv_get(b, key), seen)) {
      return 0;
    }
  }
  return 1;
}

static zx_value is_deep_strict_equal(zx_value a, zx_value b) {
  return zxv_boolean(deep_equal(a, b, zxv_array()));
}

static void zx_module_init(void) {
  zxv_type_source(
      "export declare const promisify: { <T>(fn: { __promisify__: T; }): T; "
      "<R>(fn: (done: (error: any, value: R) => void) => void): () => "
      "Promise<R>; <A, R>(fn: (a: A, done: (error: any, value: R) => void) => "
      "void): (a: A) => Promise<R>; <A, B, R>(fn: (a: A, b: B, done: (error: "
      "any, value: R) => void) => void): (a: A, b: B) => Promise<R>; <A, B, C, "
      "R>(fn: (a: A, b: B, c: C, done: (error: any, value: R) => void) => "
      "void): (a: A, b: B, c: C) => Promise<R>; <A, B, C, D, R>(fn: (a: A, b: "
      "B, c: C, d: D, done: (error: any, value: R) => void) => void): (a: A, b: "
      "B, c: C, d: D) => Promise<R>; };\n"
      "export declare const isDeepStrictEqual: (a: unknown, b: unknown) => "
      "boolean;\n");
  zxv_export("promisify", zxv_callback(promisify));
  zxv_export("isDeepStrictEqual", zxv_callback(is_deep_strict_equal));
}
