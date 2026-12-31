#ifndef ZIRAN_PROCESS_REALPATH_HOST_H
#define ZIRAN_PROCESS_REALPATH_HOST_H

#include <stdlib.h>

/* POSIX.1-2008. Resolve an existing path in one call, preserving native bytes
 * and errno. The caller owns the result and releases it with free(). */
static inline char *zx_process_realpath(const char *path) {
  return realpath(path, NULL);
}
#endif
