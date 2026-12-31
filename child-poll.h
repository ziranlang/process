#ifndef ZIRAN_PROCESS_CHILD_POLL_H
#define ZIRAN_PROCESS_CHILD_POLL_H
#include <poll.h>
#include <sys/syscall.h>

/* A pidfd remains pollable after waitpid removes the child. Its lifetime
 * belongs to the guest open description, independently of the wait table. */
typedef struct {
  ProcessChildren *owner;
  int fd;
} ChildDescriptor;

static void child_descriptor_free(void *data) {
  ChildDescriptor *p = data;
  if (p->fd >= 0) {
    close(p->fd);
  }
  free(p);
}

static const ZxClass child_pidfd_class = {.name = "process.pidfd",
                                          .finalize = child_descriptor_free};

static int child_pidfd_open(ZxRuntime *r, ProcessChildren *children, ZxValue request,
                            ZxValue *handle) {
  int pid, flags;
  if (spawn_integer(r, request, "pid", &pid) || pid <= 0 ||
      spawn_integer(r, request, "flags", &flags) || (flags & ~O_NONBLOCK)) {
    return EINVAL;
  }
  ProcessChild *entry = process_owned(children, pid);
  if (!entry) {
    return ECHILD;
  }
#ifdef SYS_pidfd_open
  int fd = (int)syscall(SYS_pidfd_open, entry->pid, flags);
  if (fd < 0) {
    return errno;
  }
  ChildDescriptor *p = malloc(sizeof *p);
  if (!p) {
    close(fd);
    return ENOMEM;
  }
  p->owner = children;
  p->fd = fd;
  *handle = zx_userdata(r, &child_pidfd_class, p, zx_void());
  return 0;
#else
  return ENOSYS;
#endif
}

static int child_pidfd_close(ZxRuntime *r, ProcessChildren *children, ZxValue request) {
  ZxValue handle = zx_get(r, request, zx_utf8(r, "handle"));
  ChildDescriptor *p = zx_userdata_data(handle, &child_pidfd_class);
  if (!p || p->owner != children || p->fd < 0) {
    return EBADF;
  }
  int fd = p->fd;
  p->fd = -1;
  return close(fd) ? errno : 0;
}

#include "inet-host.h"

/* Only opaque sockets, pidfds and pipe ends issued by the process service enter
 * ppoll. Guest slot numbers and numeric host descriptors are never inputs. */
static int child_poll_item(ZxRuntime *r, ProcessChildren *children, ZxValue item,
                           struct pollfd *out) {
  int end, events;
  if (item.type != ZX_OBJECT || spawn_integer(r, item, "end", &end) ||
      spawn_integer(r, item, "events", &events) || events < SHRT_MIN ||
      events > SHRT_MAX) {
    return EINVAL;
  }
  ZxValue handle = zx_get(r, item, zx_utf8(r, "handle"));
  ChildDescriptor *p = zx_userdata_data(handle, &child_pidfd_class);
  ChildDescriptor *tcp = zx_userdata_data(handle, &inet_class);
  SpawnPipe *pipe = zx_userdata_data(handle, &spawn_pipe_class);
  if (p && p->owner == children && end == -1) {
    out->fd = p->fd;
  } else if (tcp && tcp->owner == children && end == O_RDWR) {
    out->fd = tcp->fd;
  } else if (pipe && pipe->owner == r && (unsigned)end <= 1) {
    out->fd = pipe->fd[end];
  } else {
    return EBADF;
  }
  out->events = (short)events;
  return out->fd < 0 ? EBADF : 0;
}

static int child_poll_wait(ZxRuntime *r, ProcessChildren *children, ZxValue request,
                           ZxValue *result) {
  ZxValue list = zx_get(r, request, zx_utf8(r, "items"));
  double seconds = file_number(r, request, "seconds", NAN);
  int nanos;
  if (list.type != ZX_ARRAY || !list.heap->length || list.heap->length > 1048576 ||
      !(seconds >= -1 && seconds <= 9223372036.0 && seconds == floor(seconds)) ||
      spawn_integer(r, request, "nanos", &nanos) || nanos < 0 || nanos >= 1000000000) {
    return EINVAL;
  }
  size_t count = list.heap->length;
  struct pollfd *fds = calloc(count, sizeof *fds);
  if (!fds) {
    return ENOMEM;
  }
  int error = 0;
  for (size_t i = 0; !error && i < count; ++i) {
    error = list.heap->length == count
                ? child_poll_item(r, children, list.heap->items[i], &fds[i])
                : EINVAL;
  }
  struct timespec delay = {(time_t)seconds, nanos};
  if (!error && ppoll(fds, count, seconds < 0 ? NULL : &delay, NULL) < 0) {
    error = errno;
  }
  if (!error) {
    ZxValue *values = malloc(count * sizeof *values);
    if (values) {
      for (size_t i = 0; i < count; ++i) {
        values[i] = zx_number(fds[i].revents);
      }
      *result = zx_array(r, values, count);
      free(values);
    } else {
      error = ENOMEM;
    }
  }
  free(fds);
  return error;
}
#endif
