#ifndef ZIRAN_PROCESS_INET_HOST_H
#define ZIRAN_PROCESS_INET_HOST_H
#include <arpa/inet.h>
#include <netinet/tcp.h>
#include <sys/socket.h>

/* Unlike the client stream service these descriptors share ppoll and the
 * last-alias lifetime of pipes and pidfds. Never export a host fd. */
static const ZxClass inet_class = {.name = "process.loopback",
                                   .finalize = child_descriptor_free};

static int inet_handle(ZxRuntime *r, ProcessChildren *owner, int fd, ZxValue *value) {
  if (fd < 0) {
    return errno;
  }
  ChildDescriptor *p = malloc(sizeof *p);
  if (!p) {
    close(fd);
    return ENOMEM;
  }
  p->owner = owner;
  p->fd = fd;
  *value = zx_userdata(r, &inet_class, p, zx_void());
  return 0;
}

static int inet_local(const struct sockaddr_storage *address, size_t n) {
  if (address->ss_family == AF_INET && n == sizeof(struct sockaddr_in)) {
    const struct sockaddr_in *a = (const void *)address;
    return (ntohl(a->sin_addr.s_addr) >> 24) == 127;
  }
  if (address->ss_family == AF_INET6 && n == sizeof(struct sockaddr_in6)) {
    const struct sockaddr_in6 *a = (const void *)address;
    return IN6_IS_ADDR_LOOPBACK(&a->sin6_addr);
  }
  return 0;
}

static int inet_option(int level, int option) {
  if (level == SOL_SOCKET) {
    return option == SO_REUSEADDR || option == SO_KEEPALIVE || option == SO_ERROR ||
           option == SO_DOMAIN || option == SO_TYPE || option == SO_PROTOCOL ||
           option == SO_ACCEPTCONN || option == SO_RCVBUF || option == SO_SNDBUF;
  }
  if (level == IPPROTO_TCP) {
    return option == TCP_NODELAY || option == TCP_KEEPIDLE || option == TCP_KEEPINTVL ||
           option == TCP_KEEPCNT;
  }
  return level == IPPROTO_IPV6 && option == IPV6_V6ONLY;
}

static int inet_request(ZxRuntime *r, ProcessChildren *owner, ZxValue req,
                        const char *op, ZxValue *value) {
  int arg;
  if (spawn_integer(r, req, "arg", &arg)) {
    return EINVAL;
  }
  if (!strcmp(op, "open")) {
    if (arg != AF_INET && arg != AF_INET6) {
      return EAFNOSUPPORT;
    }
    return inet_handle(r, owner, socket(arg, SOCK_STREAM | SOCK_CLOEXEC, 0), value);
  }
  ZxValue handle = zx_get(r, req, zx_utf8(r, "handle"));
  ChildDescriptor *p = zx_userdata_data(handle, &inet_class);
  if (!p || p->owner != owner || p->fd < 0) {
    return EBADF;
  }
  int fd = p->fd;
  if (!strcmp(op, "close")) {
    p->fd = -1;
    return close(fd) ? errno : 0;
  }
  struct sockaddr_storage address = {0};
  struct sockaddr *addr = (void *)&address;
  socklen_t len = sizeof address;
  if (!strcmp(op, "name") || !strcmp(op, "listen")) {
    if (!strcmp(op, "listen")) {
      /* listen on an unbound socket would silently bind all interfaces. */
      if (getsockname(fd, addr, &len)) {
        return errno;
      }
      if (!inet_local(&address, len)) {
        return EACCES;
      }
      return listen(fd, arg) ? errno : 0;
    }
    if (arg ? getpeername(fd, addr, &len) : getsockname(fd, addr, &len)) {
      return errno;
    }
    *value = zx_byte_string(r, (char *)addr, len);
    return 0;
  }
  if (!strcmp(op, "shutdown")) {
    return shutdown(fd, arg) ? errno : 0;
  }
  if (!strcmp(op, "nonblock")) {
    return fcntl(fd, F_SETFL, arg ? O_NONBLOCK : 0) ? errno : 0;
  }
  if (!strcmp(op, "accept")) {
    return inet_handle(r, owner, accept4(fd, NULL, NULL, SOCK_CLOEXEC), value);
  }
  if (!strcmp(op, "getopt") || !strcmp(op, "setopt")) {
    int option, setting = 0;
    if (spawn_integer(r, req, "option", &option) || !inet_option(arg, option)) {
      return ENOPROTOOPT;
    }
    len = sizeof setting;
    if (!strcmp(op, "setopt")) {
      if (spawn_integer(r, req, "setting", &setting)) {
        return EINVAL;
      }
      return setsockopt(fd, arg, option, &setting, len) ? errno : 0;
    }
    if (getsockopt(fd, arg, option, &setting, &len)) {
      return errno;
    }
    *value = zx_number(setting);
    return 0;
  }
  if (!strcmp(op, "read")) {
    int size;
    if (arg & ~(MSG_PEEK | MSG_DONTWAIT | MSG_WAITALL) ||
        spawn_integer(r, req, "size", &size) || (unsigned)size > 131072) {
      return EINVAL;
    }
    char *data = malloc((size_t)size + 1);
    if (!data) {
      return ENOMEM;
    }
    ssize_t n = recv(fd, data, size, arg);
    int error = n < 0 ? errno : 0;
    if (!error) {
      *value = zx_byte_string(r, data, n);
    }
    free(data);
    return error;
  }
  ZxValue data = zx_get(r, req, zx_utf8(r, "data"));
  if (data.type != ZX_STRING || !zx_byte_view(r, data)) {
    return EINVAL;
  }
  size_t n = data.heap->length;
  if (!strcmp(op, "write")) {
    if (arg & ~(MSG_DONTWAIT | MSG_NOSIGNAL | MSG_MORE) || n > 131072) {
      return EINVAL;
    }
    ssize_t sent = send(fd, zx_byte_view(r, data), n, arg | MSG_NOSIGNAL);
    if (sent < 0) {
      return errno;
    }
    *value = zx_number(sent);
    return 0;
  }
  if (n > sizeof address) {
    return EINVAL;
  }
  memcpy(addr, zx_byte_view(r, data), n);
  if (!inet_local(&address, n)) {
    return EACCES;
  }
  if (!strcmp(op, "bind")) {
    return bind(fd, addr, n) ? errno : 0;
  }
  if (!strcmp(op, "connect")) {
    return connect(fd, addr, n) ? errno : 0;
  }
  return EINVAL;
}
#endif
