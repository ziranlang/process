#include <ziran_value.h>

static zx_value open(zx_value leave) {
  return zxv_call1(zxv_native("process.openConsole"),
                   zxv_is_string(leave) ? leave : zxv_string(""));
}

static zx_value close(void) {
  return zxv_call0(zxv_native("process.closeConsole"));
}

static zx_value size(void) {
  zx_value found = zxv_call0(zxv_native("process.consoleSize"));
  if (!zxv_is_array(found)) {
    return zxv_null();
  }
  return zxv_record("columns", zxv_get(found, zxv_number(0)), "rows",
                    zxv_get(found, zxv_number(1)));
}

static zx_value read(zx_value milliseconds) {
  return zxv_call1(zxv_native("process.readConsole"), milliseconds);
}

static zx_value write(zx_value text) {
  return zxv_call1(zxv_native("process.writeConsole"), text);
}

static void zx_module_init(void) {
  zxv_type_source(
      "export interface Size { columns: number; rows: number; }\n"
      "export declare const open: (leave?: string) => boolean;\n"
      "export declare const close: () => void;\n"
      "export declare const size: () => Size | null;\n"
      "export declare const read: (milliseconds: number) => string | null;\n"
      "export declare const write: (text: string) => boolean;\n");
  zxv_export("open", zxv_callback(open));
  zxv_export("close", zxv_callback(close));
  zxv_export("size", zxv_callback(size));
  zxv_export("read", zxv_callback(read));
  zxv_export("write", zxv_callback(write));
}
