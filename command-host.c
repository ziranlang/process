#include "arguments.h"
#include "../host/services.h"
#include <math.h>

/* Only invocation facts and the command result cross this boundary. */
static ZxValue command_call(ZxRuntime *r, void *state, ZxValue request) {
  (void)state;
  if (request.type == ZX_NULL) {
    return process_arguments(r);
  }
  if (request.type == ZX_STRING) {
    char *name = zx_to_utf8(r, request);
    const char *value = getenv(name);
    free(name);
    return value ? zx_utf8(r, value) : zx_null();
  }
  if (request.type == ZX_OBJECT) {
    ZxValue status = zx_get(r, request, zx_utf8(r, "status"));
    if (status.type == ZX_NUMBER && status.number >= 0 && status.number <= 255 &&
        floor(status.number) == status.number) {
      exit((int)status.number);
    }
  }
  zx_error("invalid command request");
}

void zx_process_prepare(ZxRuntime *r, void *platform) {
  (void)platform;
  zx_register_value_service(r, "process", command_call, NULL, NULL);
}
