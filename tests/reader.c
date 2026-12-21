#include <ziran_value.h>
#include <assert.h>

int main(void) {
  zx_value file = zxv_call1(zxv_import("../process.ts", "openRegularFile"),
                            zxv_string("README.md"));
  zx_value bytes = zxv_method2(file, "read", zxv_number(2), zxv_number(2));
  assert(zxv_length(bytes) == 2 &&
         zxv_as_number(zxv_get(bytes, zxv_number(0))) == 112 &&
         zxv_as_number(zxv_get(bytes, zxv_number(1))) == 114);
  zxv_method0(file, "close");
  zxv_method0(file, "close");
  zxv_print(zxv_string("PASS: C99 owned regular-file reader"));
  return 0;
}
