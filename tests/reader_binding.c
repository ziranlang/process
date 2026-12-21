#include <ziran_value.h>

static void zx_module_init(void) {
  zx_value open = zxv_import("../process.ts", "openRegularFile");
  zxv_export("openRegularFile", open);
  zxv_export("Reader", zxv_record("openRegularFile", open));
}
