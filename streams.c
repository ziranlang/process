/* Standard stream byte operations preserve embedded NUL and split UTF-8. */
#include <stdio.h>
#include <stdlib.h>
#include <zx.h>

static double read_byte(void) {
  return fgetc(stdin);
}

static double write_bytes(Value bytes, double channel) {
  FILE *out = channel == 2 ? stderr : stdout;
  int n = zx_length(bytes), i = 0;
  for (; i < n; i++) {
    if (fputc((unsigned char)zx_number(zx_get(bytes, i)), out) == EOF) {
      break;
    }
  }
  if (fflush(out) == EOF) {
    return -1;
  }
  return i;
}

static void terminate_process(double code) {
  _Exit((int)code);
}

static void zx_module_init(void) {
  zxv_type_source("export declare function readByte(): number;\n"
                  "export declare function writeBytes(bytes: number[] | Uint8Array, "
                  "channel: number): number;\n"
                  "export declare function terminate(code: number): void;\n");
  zxv_export("terminate", zxv_callback(terminate_process));
  zxv_export("readByte", zxv_callback(read_byte));
  zxv_export("writeBytes", zxv_callback(write_bytes));
}
