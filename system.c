/* Keep process queries and file requests on the same service used by native
 * commands. Identity replies retain the host's leading errno field. */
#include "facts.h"

static zx_value identity(double kind) {
  return zxv_call2(zxv_native("host.identity"), zxv_number(kind), zxv_number(0));
}

static double page_size(void) {
  zx_value reply = zxv_call2(zxv_native("host.machine"), zxv_number(2), zxv_number(0));
  if (zxv_as_number(zxv_get(reply, zxv_number(0)))) {
    zxv_throw(zxv_string("unavailable host page size"));
  }
  return zxv_as_number(zxv_get(reply, zxv_number(1)));
}

static zx_value environment(void) {
  zx_value values = process_fact(zxv_string("environment"));
  zx_value keys = zxv_keys(values), entries = zxv_array();
  for (int i = 0; i < zxv_length(keys); i++) {
    zx_value key = zxv_get(keys, zxv_number(i));
    zxv_append(entries, key);
    zxv_append(entries, zxv_get(values, key));
  }
  return entries;
}

static zx_value file_request(zx_value request) {
  if (!zxv_is_string(zxv_get(request, zxv_string("file")))) {
    zxv_throw(zxv_string("expected file operation"));
  }
  zx_value data = zxv_get(request, zxv_string("data"));
  if (zxv_is_array(data)) {
    zxv_set(request, zxv_string("data"), zxv_new_bytes(data));
  }
  return zxv_call1(zxv_value_service("process"), request);
}

static zx_value child_request(zx_value request) {
  if (!zxv_is_string(zxv_get(request, zxv_string("child")))) {
    zxv_throw(zxv_string("expected child operation"));
  }
  return zxv_call1(zxv_value_service("process"), request);
}

static void zx_module_init(void) {
  zxv_export("childRequest", zxv_callback(child_request));
  zxv_export("identity", zxv_callback(identity));
  zxv_export("pageSize", zxv_callback(page_size));
  zxv_export("environment", zxv_callback(environment));
  zxv_export("fact", zxv_callback(process_fact));
  zxv_export("fileRequest", zxv_callback(file_request));
}
