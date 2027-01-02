#ifndef ZIRAN_PROCESS_TCP_STREAM_HOST_H
#define ZIRAN_PROCESS_TCP_STREAM_HOST_H

#include <arpa/inet.h>
#include <netinet/tcp.h>
#include <sys/socket.h>

static int ipv4_peer(ZxRuntime *r, ZxValue request, struct sockaddr_in *peer) {
  double address = file_number(r, request, "address", -1);
  double port = file_number(r, request, "port", -1);
  if (!(address >= 0 && address <= 4294967295.0 && address == (uint32_t)address &&
        port >= 1 && port <= 65535 && port == (uint16_t)port)) {
    return 0;
  }
  *peer = (struct sockaddr_in){.sin_family = AF_INET,
                               .sin_addr.s_addr = htonl((uint32_t)address),
                               .sin_port = htons((uint16_t)port)};
  return 1;
}

/* The stream registry resolves the private AF_INET handle before dispatch.
 * Only numeric IPv4 endpoints and the two client options used by HTTP cross
 * this boundary. The caller cannot supply a host descriptor or native flags. */
static ZxValue tcp_stream_request(ZxRuntime *r, int fd, ZxValue request,
                                  const char *op) {
  int result = 0;
  if (!strcmp(op, "connect")) {
    struct sockaddr_in peer;
    if (!ipv4_peer(r, request, &peer)) {
      return file_error(r, EINVAL, op, NULL, NULL);
    }
    result = connect(fd, (struct sockaddr *)&peer, sizeof peer);
  } else if (!strcmp(op, "nodelay") || !strcmp(op, "reuseaddr") || !strcmp(op, "setfl")) {
    double value = file_number(r, request, "enabled", -1);
    if (value != 0 && value != 1) {
      return file_error(r, EINVAL, op, NULL, NULL);
    }
    int enabled = (int)value;
    if (!strcmp(op, "reuseaddr")) {
      result = setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &enabled, sizeof enabled);
    } else if (!strcmp(op, "nodelay")) {
      result = setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &enabled, sizeof enabled);
    } else {
      int flags = fcntl(fd, F_GETFL);
      result = flags < 0 ? -1
                         : fcntl(fd, F_SETFL,
                                 enabled ? flags | O_NONBLOCK : flags & ~O_NONBLOCK);
    }
  } else if (!strcmp(op, "getfl")) {
    int flags = fcntl(fd, F_GETFL);
    result = flags < 0 ? -1 : !!(flags & O_NONBLOCK);
  } else {
    return file_error(r, ENOSYS, op, NULL, NULL);
  }
  return result < 0 ? file_error(r, errno, op, NULL, NULL)
                    : file_reply(r, "value", zx_number(result));
}
#endif
