#include <math.h>
#include <ziran_value.h>

static zx_value host(zx_value request) {
  return zxv_call1(zxv_value_service("process"), request);
}

zx_value zx_command_argv(void) {
  zx_value words = host(zxv_null());
  if (!zxv_is_array(words)) {
    zxv_throw(zxv_string("command arguments unavailable"));
  }
  return words;
}

zx_value zx_command_env(zx_value name) {
  if (!zxv_is_string(name) || !zxv_length(name) ||
      zxv_as_number(zxv_method1(name, "indexOf", zxv_char(0))) >= 0 ||
      zxv_as_number(zxv_method1(name, "indexOf", zxv_char('='))) >= 0) {
    return zxv_null();
  }
  zx_value value = host(name);
  return zxv_is_string(value) && zxv_length(value) ? value : zxv_null();
}

void zx_command_finish(zx_value result) {
  zx_value status = zxv_get(result, zxv_string("status"));
  zx_value output = zxv_get(result, zxv_string("output"));
  if (!zxv_is_number(status) || !zxv_is_string(output)) {
    zxv_throw(zxv_string("invalid command result"));
  }
  double code = zxv_as_number(status);
  if (!(code >= 0 && code <= 255 && floor(code) == code)) {
    zxv_throw(zxv_string("invalid command status"));
  }
  if (zxv_length(output)) {
    zxv_print(output);
  }
  host(result);
}
