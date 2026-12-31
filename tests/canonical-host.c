#define _POSIX_C_SOURCE 200809L
#include "../canonical-host.h"
#include <assert.h>
#include <string.h>

static int check(const char *name, void *context) {
  assert(!strcmp(name, "127.0.0.1"));
  ++*(int *)context;
  return 1;
}

int main(void) {
  int seen = 0;
  assert(zx_process_canonical_names(NULL, check, &seen) == EAI_NONAME);
  assert(zx_process_canonical_names("", check, &seen) == EAI_NONAME);
  assert(zx_process_canonical_names("127.0.0.1", NULL, &seen) == EAI_NONAME);
  assert(zx_process_canonical_names("127.0.0.1", check, &seen) == 0);
  assert(seen == 1);
}
