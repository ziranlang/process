#ifndef ZIRAN_PROCESS_FACTS_H
#define ZIRAN_PROCESS_FACTS_H

#include <ziran_value.h>

/* A fact the host does not have is null. */
static zx_value process_fact(zx_value name) {
  return zxv_call1(zxv_value_service("process"), zxv_record("fact", name));
}

static zx_value process_string_fact(zx_value name) {
  zx_value result = process_fact(name);
  if (!zxv_is_string(result)) {
    zxv_throw(zxv_concat(zxv_string("Unavailable process fact: "), name));
  }
  return result;
}

#endif
