#ifndef ZIRAN_PROCESS_HOSTNAME_HOST_H
#define ZIRAN_PROCESS_HOSTNAME_HOST_H

#include <stddef.h>
#include <sys/utsname.h>

/* Borrow the raw POSIX node name from caller storage. No DNS or encoding
 * conversion here. The ZX service converts at its string boundary. */
static inline const char *zx_process_hostname(struct utsname *storage) {
  return uname(storage) == 0 ? storage->nodename : NULL;
}

#endif
