#ifndef ZIRAN_PROCESS_COMMAND_LINE_H
#define ZIRAN_PROCESS_COMMAND_LINE_H
#include <stddef.h>
#include <zx.h>

/* Command-line arguments for C programs, whose main starts without any.
 * Index 0 is the program. The caller frees the text. Returns NULL past the
 * last argument. */
static inline char *ziran_command_argument(int index) {
  zx_value words = zx_call(zx_import("ziran/process/process", "argv"));
  if (!zxv_is_array(words) || index < 0 || index >= zxv_length(words)) {
    return NULL;
  }
  return zxv_utf8(zx_get(words, index));
}
#endif
