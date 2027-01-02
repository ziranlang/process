#ifndef ZIRAN_PROCESS_CHILD_HOST_H
#define ZIRAN_PROCESS_CHILD_HOST_H
#include "child-ops.h"
#include "spawn-host.h"
#include "child-poll.h"
#include "child-signal.h"
#include <signal.h>
#include <grp.h>
#include <dirent.h>

/* The child resumes the VM, so the async-signal-safe subset available after
 * a multithreaded fork is insufficient. Read the kernel's current count,
 * including threads outside pthreads. A joined thread no longer counts. */
static int process_single_thread(void) {
  FILE *status = fopen("/proc/self/status", "re");
  if (!status) {
    return ENOTSUP;
  }
  char line[256];
  int threads = 0;
  while (fgets(line, sizeof line, status)) {
    if (sscanf(line, "Threads: %d", &threads) == 1) {
      break;
    }
  }
  fclose(status);
  return threads == 1 ? 0 : ENOTSUP;
}

static int process_fork(ProcessChildren *children, int *pid) {
  if (process_single_thread()) {
    return ENOTSUP;
  }
  struct sigaction action;
  if (sigaction(SIGCHLD, NULL, &action)) {
    return errno;
  }
  if (action.sa_handler != SIG_DFL || (action.sa_flags & SA_NOCLDWAIT)) {
    return ENOTSUP;
  }
  ProcessChild *entry = malloc(sizeof *entry);
  if (!entry) {
    return ENOMEM;
  }
  pid_t child = fork();
  if (child < 0) {
    int error = errno;
    free(entry);
    return error;
  }
  if (child) {
    process_track(children, entry, child);
  } else {
    free(entry);
    process_children_current(children);
  }
  *pid = child;
  return 0;
}

static char **child_words(ZxRuntime *r, ZxValue words) {
  if (words.type != ZX_ARRAY) {
    return NULL;
  }
  size_t n = words.heap->length;
  char **result = calloc(n + 1, sizeof *result);
  if (!result) {
    return NULL;
  }
  for (size_t i = 0; i < n; i++) {
    ZxValue value = words.heap->items[i];
    size_t size = 0;
    if (value.type != ZX_STRING || !(result[i] = zx_to_utf8_bytes(r, value, &size)) ||
        strlen(result[i]) != size) {
      process_free_words(result);
      return NULL;
    }
  }
  return result;
}

static int child_id_valid(double id) {
  return id >= 0 && id <= UINT32_MAX && floor(id) == id;
}

static int child_setgroups(ZxValue list) {
  if (list.type != ZX_ARRAY || list.heap->length > NGROUPS_MAX) {
    return EINVAL;
  }
  size_t count = list.heap->length;
  gid_t *groups = count ? calloc(count, sizeof *groups) : NULL;
  if (count && !groups) {
    return ENOMEM;
  }
  for (size_t i = 0; i < count; ++i) {
    ZxValue id = list.heap->items[i];
    if (id.type != ZX_NUMBER || !child_id_valid(id.number)) {
      free(groups);
      return EINVAL;
    }
    groups[i] = (gid_t)id.number;
  }
  int error = setgroups(count, groups) ? errno : 0;
  free(groups);
  return error;
}

/* Keep the runner's descriptors private. Restore every changed flag if the
 * image survives a failed exec. Only a single thread may swap environ. */
static int child_execvp(const char *path, char **args, char **env) {
  extern char **environ;
  if (!path || !args || !env) {
    return EINVAL;
  }
  if (process_single_thread()) {
    return ENOTSUP;
  }
  DIR *dir = opendir("/proc/self/fd");
  if (!dir) {
    return errno;
  }
  int *changed = NULL, error = 0;
  size_t count = 0;
  for (;;) {
    errno = 0;
    struct dirent *entry = readdir(dir);
    if (!entry) {
      error = errno;
      break;
    }
    int fd = atoi(entry->d_name);
    if (fd < 3 || fd == dirfd(dir)) {
      continue;
    }
    int flags = fcntl(fd, F_GETFD);
    if (flags < 0) {
      error = errno;
      break;
    }
    if (flags & FD_CLOEXEC) {
      continue;
    }
    int *next = realloc(changed, (count + 1) * sizeof *next);
    if (!next) {
      error = ENOMEM;
      break;
    }
    changed = next;
    if (fcntl(fd, F_SETFD, FD_CLOEXEC)) {
      error = errno;
      break;
    }
    changed[count++] = fd;
  }
  closedir(dir);
  if (!error) {
    char **saved = environ;
    environ = env;
    execvp(path, args);
    error = errno;
    environ = saved;
  }
  while (count) {
    fcntl(changed[--count], F_SETFD, 0);
  }
  free(changed);
  return error;
}

static ZxValue child_request(ZxRuntime *r, ProcessChildren *children, ZxValue request,
                             const char *operation) {
  int value = 0, error = EINVAL;
  if (!strcmp(operation, "fork")) {
    if (request.heap->length == 1) {
      error = process_fork(children, &value);
    }
    ZxValue reply[] = {zx_number(error), zx_number(value)};
    return zx_array(r, reply, 2);
  }
  if (!strcmp(operation, "setuid") || !strcmp(operation, "setgid")) {
    double id = file_number(r, request, "id", NAN);
    if (child_id_valid(id)) {
      int result = !strcmp(operation, "setuid") ? setuid((uid_t)id) : setgid((gid_t)id);
      error = result ? errno : 0;
    }
  } else if (!strcmp(operation, "setgroups")) {
    error = child_setgroups(zx_get(r, request, zx_utf8(r, "groups")));
  } else if (!strcmp(operation, "chroot")) {
    char *path = file_text(r, request, "path");
    if (path) {
      error = chroot(path) ? errno : 0;
      free(path);
    }
  } else if (!strcmp(operation, "breakpoint")) {
    error = raise(SIGTRAP) ? errno : 0;
  } else if (!strcmp(operation, "signal")) {
    int target, number;
    if (!spawn_integer(r, request, "target", &target) &&
        !spawn_integer(r, request, "signal", &number)) {
      error = process_signal(children, target, number);
    }
  } else if (!strcmp(operation, "pidfd_close")) {
    error = child_pidfd_close(r, children, request);
  } else if (!strncmp(operation, "tcp_", 4) || !strcmp(operation, "pipe") ||
             !strcmp(operation, "pidfd_open") || !strcmp(operation, "poll")) {
    ZxValue reply[] = {zx_number(0), zx_void()};
    if (!strncmp(operation, "tcp_", 4)) {
      error = inet_request(r, children, request, operation + 4, &reply[1]);
    } else if (!strcmp(operation, "pipe")) {
      error = spawn_pipe_call(r, request, &reply[1]);
    } else if (!strcmp(operation, "poll")) {
      error = child_poll_wait(r, children, request, &reply[1]);
    } else {
      error = child_pidfd_open(r, children, request, &reply[1]);
    }
    reply[0] = zx_number(error);
    return zx_array(r, reply, error ? 1 : 2);
  } else if (!strcmp(operation, "start") || !strcmp(operation, "spawn") ||
             !strcmp(operation, "execvp")) {
    char *path = file_text(r, request, "path"), *cwd = file_text(r, request, "cwd");
    char **args = child_words(r, zx_get(r, request, zx_utf8(r, "args")));
    char **env = child_words(r, zx_get(r, request, zx_utf8(r, "env")));
    error = !strcmp(operation, "execvp") ? child_execvp(path, args, env)
            : !strcmp(operation, "spawn")
                ? spawn_request(r, children, request, path, args, env, &value)
                : process_launch(children, path, args, env, cwd, &value);
    process_free_words(args);
    process_free_words(env);
    free(path);
    free(cwd);
  } else if (!strcmp(operation, "waitid")) {
    siginfo_t info = {0};
    error = child_waitid(r, children, request, &info);
    ZxValue reply[] = {zx_number(error), zx_number(info.si_pid), zx_number(info.si_uid),
                       zx_number(info.si_code), zx_number(info.si_status)};
    return zx_array(r, reply, error ? 1 : 5);
  } else if (!strcmp(operation, "wait") || !strcmp(operation, "waitpid") ||
             !strcmp(operation, "wait4")) {
    int usage = !strcmp(operation, "wait4");
    int raw = usage || !strcmp(operation, "waitpid");
    double pid = file_number(r, request, "pid", NAN);
    double options = raw ? file_number(r, request, "options", NAN) : 0;
    if (pid >= (raw ? INT_MIN : 1) && pid <= INT_MAX && pid == floor(pid) &&
        options >= 0 && options <= INT_MAX && options == floor(options)) {
      if (!raw) {
        error = process_reap(children, (int)pid, &value);
      } else {
        int status = 0;
        struct rusage u;
        value = process_wait_usage(children, (int)pid, &status, (int)options,
                                   usage ? &u : NULL);
        if (value >= 0) {
          if (value && usage) {
            ZxValue fields[] = {zx_number(0),
                                zx_number(u.ru_utime.tv_sec),
                                zx_number(u.ru_utime.tv_usec),
                                zx_number(u.ru_stime.tv_sec),
                                zx_number(u.ru_stime.tv_usec),
                                zx_number(u.ru_maxrss),
                                zx_number(u.ru_ixrss),
                                zx_number(u.ru_idrss),
                                zx_number(u.ru_isrss),
                                zx_number(u.ru_minflt),
                                zx_number(u.ru_majflt),
                                zx_number(u.ru_nswap),
                                zx_number(u.ru_inblock),
                                zx_number(u.ru_oublock),
                                zx_number(u.ru_msgsnd),
                                zx_number(u.ru_msgrcv),
                                zx_number(u.ru_nsignals),
                                zx_number(u.ru_nvcsw),
                                zx_number(u.ru_nivcsw)};
            ZxValue reply[] = {zx_number(0), zx_number(value), zx_number(status),
                               zx_array(r, fields, sizeof fields / sizeof fields[0])};
            return zx_array(r, reply, 4);
          }
          ZxValue reply[] = {zx_number(0), zx_number(value), zx_number(status)};
          return zx_array(r, reply, 3);
        }
        error = errno;
      }
    }
  }
  ZxValue reply[] = {zx_number(error), zx_number(value)};
  return zx_array(r, reply, error ? 1 : 2);
}
#endif
