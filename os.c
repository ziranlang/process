#include "facts.h"

zx_value zx_os_homedir(void) {
  return process_string_fact(zxv_string("homedir"));
}

zx_value zx_os_hostname(void) {
  return process_string_fact(zxv_string("hostname"));
}
