/* Run in a private empty working directory. */
#include "../file-host.h"
#include <assert.h>

static ZxValue call(ZxRuntime *r, ZxValue request, const char *op, int error) {
  ZxValue reply = process_file(r, request, op);
  ZxValue problem = zx_get(r, reply, file_key(r, "error"));
  if (error) {
    assert(problem.type == ZX_OBJECT);
    assert(zx_get(r, problem, file_key(r, "errno")).number == -error);
  } else {
    assert(problem.type == ZX_VOID);
  }
  return zx_get(r, reply, file_key(r, "value"));
}

int main(void) {
  ZxRuntime runtime = {0};
  ZxRuntime *r = &runtime;
  ZxValue request = zx_object(r, NULL, NULL, 0);
  zx_set(r, request, file_key(r, "path"), file_key(r, "body.zx"));
  call(r, request, "realpath", ENOENT);
  zx_set(r, request, file_key(r, "flags"), file_key(r, "wx"));
  char input[65537];
  for (size_t i = 0; i < sizeof input; i++) {
    input[i] = (char)i;
  }
  zx_set(r, request, file_key(r, "data"), zx_byte_string(r, input, sizeof input));
  call(r, request, "write", 0);
  call(r, request, "write", EEXIST);
  assert(!symlink("body.zx", "alias"));
  zx_set(r, request, file_key(r, "path"), file_key(r, "alias"));
  char *actual = zx_to_utf8(r, call(r, request, "realpath", 0));
  char *expected = realpath("body.zx", NULL);
  assert(expected && !strcmp(actual, expected));
  free(actual);
  free(expected);
  int kind = 0;
  size_t length = 0;
  ZxValue view = call(r, request, "read", 0);
  const void *data = zx_numeric_elements(view, &kind, &length);
  assert(kind == ZX_TA_U8 && length == sizeof input && !memcmp(data, input, length));
  zx_set(r, request, file_key(r, "byteString"), zx_boolean(1));
  ZxValue raw = call(r, request, "read", 0);
  assert(raw.type == ZX_STRING && raw.heap->length == sizeof input);
  assert(!memcmp(zx_byte_view(r, raw), input, sizeof input));
  zx_set(r, request, file_key(r, "regular"), zx_boolean(1));
  call(r, request, "read", ELOOP);
  zx_set(r, request, file_key(r, "path"), file_key(r, "."));
  call(r, request, "read", EINVAL);
  zx_set(r, request, file_key(r, "path"), file_key(r, "alias"));
  assert(!unlink("alias") && !unlink("body.zx"));
  zx_set(r, request, file_key(r, "data"), zx_byte_string(r, "", 0));
  call(r, request, "write", 0);
  raw = call(r, request, "read", 0);
  assert(zx_byte_view(r, raw) && !raw.heap->length);
  assert(!unlink("alias"));
  zx_dispose(r);
  return 0;
}
