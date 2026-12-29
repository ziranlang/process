#ifndef ZIRAN_PROCESS_CHILD_OPS_H
#define ZIRAN_PROCESS_CHILD_OPS_H
#include "child-wait.h"
#include <errno.h>
#include <spawn.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

static void process_free_words(char **words) {
  if (words) {
    for (size_t i = 0; words[i]; i++) {
      free(words[i]);
    }
    free(words);
  }
}

static int process_spawn(ProcessChildren *children, const char *path, char **argv,
                         char **env, posix_spawn_file_actions_t *actions,
                         posix_spawnattr_t *attrs, int *pid) {
  /* Authority comes from the attributes used at launch, never from the
   * child's current group alone. Joining an existing group grants nothing. */
  short flags = 0;
  pid_t group = 0;
  if (attrs) {
    int error = posix_spawnattr_getflags(attrs, &flags);
    if (!error && (flags & POSIX_SPAWN_SETPGROUP)) {
      error = posix_spawnattr_getpgroup(attrs, &group);
    }
    if (error) {
      return error;
    }
  }
  ProcessChild *entry = malloc(sizeof *entry);
  if (!entry) {
    return ENOMEM;
  }
  pid_t child;
  int code = posix_spawn(&child, path, actions, attrs, argv, env);
  if (!code) {
    process_track(children, entry, child);
    if ((flags & POSIX_SPAWN_SETPGROUP) && !group) {
      entry->group = PROCESS_NEW_GROUP;
    }
#ifdef POSIX_SPAWN_SETSID
    if (flags & POSIX_SPAWN_SETSID) {
      entry->group = PROCESS_NEW_SESSION;
    }
#endif
    *pid = child;
  } else {
    free(entry);
  }
  return code;
}

/* Supply the exact argument and environment vectors. No shell or path lookup.
 * Files omitted by the caller are closed in the child only. */
static int process_launch(ProcessChildren *children, const char *path, char **argv,
                          char **env, const char *cwd, int *pid) {
  if (!path || !argv || !env || !cwd) {
    return EINVAL;
  }
  posix_spawn_file_actions_t actions;
  int code = posix_spawn_file_actions_init(&actions);
  if (code) {
    return code;
  }
  if (*cwd) {
#if defined(__GLIBC__) && defined(_GNU_SOURCE)
    code = posix_spawn_file_actions_addchdir_np(&actions, cwd);
#else
    code = ENOTSUP;
#endif
  }
  for (int fd = 0; !code && fd < 3; fd++) {
    code = posix_spawn_file_actions_addclose(&actions, fd);
  }
  if (!code) {
    code = process_spawn(children, path, argv, env, &actions, NULL, pid);
  }
  posix_spawn_file_actions_destroy(&actions);
  return code;
}

static int process_reap(ProcessChildren *children, int pid, int *exit_code) {
  if (pid <= 0) {
    return EINVAL;
  }
  int status;
  pid_t result;
  do {
    result = process_wait(children, pid, &status, 0);
  } while (result < 0 && errno == EINTR);
  if (result < 0) {
    return errno;
  }
  *exit_code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
  return 0;
}
#endif
