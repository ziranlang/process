#ifndef ZIRAN_PROCESS_FACTS_H
#define ZIRAN_PROCESS_FACTS_H

#include <ziran_value.h>

static zx_value process_string_fact(zx_value name) {
  zx_value request = zxv_record("fact", name);
  zx_value result = zxv_call1(zxv_value_service("process"), request);
  if (!zxv_is_string(result)) {
    zxv_throw(zxv_concat(zxv_string("Unavailable process fact: "), name));
  }
  return result;
}

#endif
