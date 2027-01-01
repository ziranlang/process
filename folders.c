#include <zx.h>
#include <math.h>

static double limit(Value options, const char *name, double usual) {
  Value value = zx_truth(options) ? zx_get(options, name) : zxv_undefined();
  if (zxv_equal(value, zxv_undefined()) || zxv_equal(value, zx_null())) {
    return usual;
  }
  double number = zxv_is_number(value) ? zxv_as_number(value) : -1;
  if (!(number >= 0 && number <= 4294967295.0 && number == floor(number))) {
    zxv_throw(zxv_error(zxv_concat(zx(name), zx(" is a whole number from zero"))));
  }
  return number;
}

static Value flag(Value options, const char *name) {
  return zx_bool(zx_truth(options) && zx_truth(zx_get(options, name)));
}

static Value walk(Value root, Value options) {
  return zx_call(zxv_native("process.walkFolder"), root, limit(options, "depth", 64),
                 limit(options, "folders", 10000), limit(options, "entries", 100000),
                 flag(options, "followLinks"), flag(options, "skipHidden"));
}

static Value copy(Value from, Value to, Value options) {
  return zx_call(zxv_native("process.copyPath"), from, to, flag(options, "recursive"));
}

static Value resolve(Value path) {
  return zxv_call1(zxv_native("process.resolvePath"), path);
}

static void zx_module_init(void) {
  zxv_type_source(
      "export interface Entry { path: string; folder: boolean; }\n"
      "export interface Problem { path: string; message: string; }\n"
      "export interface Walk { entries: Entry[]; problems: Problem[]; truncated: "
      "boolean; }\n"
      "export interface WalkOptions { depth?: number; folders?: number; entries?: "
      "number; followLinks?: boolean; skipHidden?: boolean; }\n"
      "export declare const walk: (root: string, options?: WalkOptions) => Walk;\n"
      "export declare const copy: (from: string, to: string, options?: { recursive?: "
      "boolean }) => void;\n"
      "export declare const resolve: (path: string) => string;\n");
  zxv_export("walk", zxv_callback(walk));
  zxv_export("copy", zxv_callback(copy));
  zxv_export("resolve", zxv_callback(resolve));
}
