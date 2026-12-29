#ifndef ZIRAN_PROCESS_SPAWN_HOST_H
#define ZIRAN_PROCESS_SPAWN_HOST_H
#include "spawn-pipe.h"
#include <signal.h>

static int spawn_signals(ZxRuntime *r, ZxValue request, const char *key,
                         sigset_t *set) {
  ZxValue list = zx_get(r, request, zx_utf8(r, key));
  if (list.type != ZX_ARRAY || list.heap->length > 64) {
    return EINVAL;
  }
  sigemptyset(set);
  for (size_t i = 0; i < list.heap->length; ++i) {
    ZxValue sig = list.heap->items[i];
    if (sig.type != ZX_NUMBER ||
        !(sig.number >= 1 && sig.number <= 64 && sig.number == floor(sig.number))) {
      return EINVAL;
    }
    /* glibc reserves two internal realtime signals. */
    if (sig.number >= 32 && sig.number < SIGRTMIN) {
      continue;
    }
    if (sigaddset(set, (int)sig.number)) {
      return errno;
    }
  }
  return 0;
}

static int spawn_attributes(ZxRuntime *r, ZxValue request, posix_spawnattr_t *attrs) {
  int flags, group, policy, error;
  struct sched_param param = {0};
  sigset_t set;
  if (spawn_integer(r, request, "flags", &flags) || (flags & ~511) ||
      spawn_integer(r, request, "group", &group) ||
      spawn_integer(r, request, "policy", &policy) ||
      spawn_integer(r, request, "priority", &param.sched_priority)) {
    return EINVAL;
  }
  /* CLOEXEC_DEFAULT is implemented while building the descriptor map. */
  error = posix_spawnattr_setflags(attrs, flags & 255);
  if (!error && (flags & POSIX_SPAWN_SETPGROUP)) {
    error = posix_spawnattr_setpgroup(attrs, group);
  }
  if (!error && (flags & POSIX_SPAWN_SETSCHEDULER)) {
    error = posix_spawnattr_setschedpolicy(attrs, policy);
  }
  if (!error && (flags & (POSIX_SPAWN_SETSCHEDULER | POSIX_SPAWN_SETSCHEDPARAM))) {
    error = posix_spawnattr_setschedparam(attrs, &param);
  }
  if (!error && (flags & POSIX_SPAWN_SETSIGDEF)) {
    error = spawn_signals(r, request, "defaults", &set);
    if (!error) {
      error = posix_spawnattr_setsigdefault(attrs, &set);
    }
  }
  if (!error && (flags & POSIX_SPAWN_SETSIGMASK)) {
    error = spawn_signals(r, request, "mask", &set);
    if (!error) {
      error = posix_spawnattr_setsigmask(attrs, &set);
    }
  }
  return error;
}

#define SPAWN_SLOTS 1024

/* Stage each granted source above the initial image slots. Rebuild the
 * child's table before running any user action, including path opens. */
static int spawn_files(ZxRuntime *r, ZxValue request,
                       posix_spawn_file_actions_t *actions, int *staged, size_t *used) {
#ifdef __GLIBC__
#if __GLIBC_PREREQ(2, 34)
#define PROCESS_SPAWN_CLOSEFROM 1
#endif
#endif
#ifdef PROCESS_SPAWN_CLOSEFROM
  ZxValue slots = zx_get(r, request, zx_utf8(r, "slots"));
  ZxValue list = zx_get(r, request, zx_utf8(r, "actions"));
  if (slots.type != ZX_ARRAY || slots.heap->length > SPAWN_SLOTS ||
      list.type != ZX_ARRAY) {
    return EINVAL;
  }
  size_t count = slots.heap->length;
  int top = 3, error = 0, options;
  if (spawn_integer(r, request, "flags", &options)) {
    return EINVAL;
  }
  unsigned char present[SPAWN_SLOTS] = {0}, drop[SPAWN_SLOTS] = {0};
  for (size_t i = 0; i < count; ++i) {
    if (slots.heap->length != count) {
      return EINVAL;
    }
    ZxValue slot = slots.heap->items[i];
    int fd;
    if (slot.type != ZX_OBJECT || spawn_integer(r, slot, "fd", &fd) ||
        (unsigned)fd >= SPAWN_SLOTS) {
      return EBADF;
    }
    if (fd >= top) {
      top = fd + 1;
    }
  }
  for (size_t i = 0; i < count; ++i) {
    if (slots.heap->length != count) {
      return EINVAL;
    }
    ZxValue slot = slots.heap->items[i];
    int fd, source, flags, cloexec;
    if (spawn_integer(r, slot, "fd", &fd) || (unsigned)fd >= (unsigned)top ||
        spawn_integer(r, slot, "source", &source) ||
        spawn_integer(r, slot, "flags", &flags) ||
        spawn_integer(r, slot, "cloexec", &cloexec)) {
      return EINVAL;
    }
    if (present[fd]) {
      return EBADF;
    }
    present[fd] = 1;
    drop[fd] = cloexec || (options & 256);
    if (source == 3) {
      error = posix_spawn_file_actions_addopen(actions, fd, "/dev/null",
                                               flags & O_ACCMODE, 0);
    } else {
      int from = source;
      if (source == 4 || source == 5) {
        SpawnPipe *p = spawn_pair(r, slot);
        if (!p || (from = p->fd[source - 4]) < 0) {
          return EBADF;
        }
        if (fcntl(from, F_SETFL, flags & O_NONBLOCK) < 0) {
          return errno;
        }
      } else if ((unsigned)source > 2) {
        return EBADF;
      }
      int copy = fcntl(from, F_DUPFD_CLOEXEC, top);
      if (copy < 0) {
        return errno;
      }
      staged[(*used)++] = copy;
      error = posix_spawn_file_actions_adddup2(actions, copy, fd);
    }
    if (error) {
      return error;
    }
  }
  for (int fd = 0; fd < top; ++fd) {
    if (!present[fd] && (error = posix_spawn_file_actions_addclose(actions, fd))) {
      return error;
    }
  }
  if ((error = posix_spawn_file_actions_addclosefrom_np(actions, top))) {
    return error;
  }
  for (size_t i = 0; i < list.heap->length; ++i) {
    ZxValue item = list.heap->items[i];
    int kind, fd, target, flags, mode;
    if (item.type != ZX_OBJECT || spawn_integer(r, item, "kind", &kind) ||
        spawn_integer(r, item, "fd", &fd) ||
        spawn_integer(r, item, "target", &target) ||
        spawn_integer(r, item, "flags", &flags) ||
        spawn_integer(r, item, "mode", &mode)) {
      return EINVAL;
    }
    if ((unsigned)fd >= SPAWN_SLOTS || (unsigned)target >= SPAWN_SLOTS) {
      return EBADF;
    }
    char *path = file_text(r, item, "path");
    switch (kind) {
    case 0:
      error = path ? posix_spawn_file_actions_addopen(actions, fd, path, flags, mode)
                   : EINVAL;
      drop[fd] = !!(flags & O_CLOEXEC);
      break;
    case 1:
      error = posix_spawn_file_actions_addclose(actions, fd);
      drop[fd] = 0;
      break;
    case 2:
      error = posix_spawn_file_actions_adddup2(actions, fd, target);
      drop[target] = 0;
      break;
    case 3:
      error = path ? posix_spawn_file_actions_addchdir_np(actions, path) : EINVAL;
      break;
    case 4:
      error = posix_spawn_file_actions_addfchdir_np(actions, fd);
      break;
    default:
      error = EINVAL;
    }
    free(path);
    if (error) {
      return error;
    }
  }
  for (int fd = 0; fd < SPAWN_SLOTS; ++fd) {
    if (drop[fd] && (error = posix_spawn_file_actions_addclose(actions, fd))) {
      return error;
    }
  }
  return 0;
#else
  return ENOTSUP;
#endif
}

static int spawn_request(ZxRuntime *r, ProcessChildren *children, ZxValue request,
                         const char *path, char **argv, char **env, int *pid) {
  if (!path || !argv || !env) {
    return EINVAL;
  }
  posix_spawnattr_t attrs;
  posix_spawn_file_actions_t actions;
  int error = posix_spawnattr_init(&attrs);
  if (error) {
    return error;
  }
  error = posix_spawn_file_actions_init(&actions);
  if (!error) {
    int staged[SPAWN_SLOTS];
    size_t used = 0;
    error = spawn_attributes(r, request, &attrs);
    if (!error) {
      error = spawn_files(r, request, &actions, staged, &used);
    }
    if (!error) {
      error = process_spawn(children, path, argv, env, &actions, &attrs, pid);
    }
    while (used) {
      close(staged[--used]);
    }
    posix_spawn_file_actions_destroy(&actions);
  }
  posix_spawnattr_destroy(&attrs);
  return error;
}
#endif
