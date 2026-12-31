#ifndef ZIRAN_PROCESS_CANONICAL_HOST_H
#define ZIRAN_PROCESS_CANONICAL_HOST_H

#include <netdb.h>
#include <stddef.h>
#include <sys/socket.h>

/* Blocking POSIX lookup. Each name is borrowed only during the callback.
 * Return nonzero from visit to stop. Return the resolver status to the caller. */
typedef int (*ZxProcessNameVisitor)(const char *name, void *context);

static inline int zx_process_canonical_names(const char *node,
                                             ZxProcessNameVisitor visit,
                                             void *context) {
  if (!node || !*node || !visit) {
    return EAI_NONAME;
  }
  struct addrinfo hints = {0}, *results = NULL;
  hints.ai_flags = AI_CANONNAME;
  hints.ai_family = AF_UNSPEC;
  int status = getaddrinfo(node, NULL, &hints, &results);
  if (status) {
    return status;
  }
  for (const struct addrinfo *p = results; p; p = p->ai_next) {
    if (p->ai_canonname && visit(p->ai_canonname, context)) {
      break;
    }
  }
  freeaddrinfo(results);
  return 0;
}
#endif
