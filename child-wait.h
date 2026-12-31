#ifndef ZIRAN_PROCESS_CHILD_WAIT_H
#define ZIRAN_PROCESS_CHILD_WAIT_H
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum ProcessGroup { PROCESS_INHERITED, PROCESS_NEW_GROUP, PROCESS_NEW_SESSION };

typedef struct ProcessChild {
  pid_t pid;
  enum ProcessGroup group;
  struct ProcessChild *next;
} ProcessChild;

typedef struct {
  ProcessChild *head;
  pid_t owner;
} ProcessChildren;

static void process_forget(ProcessChild **link) {
  ProcessChild *entry = *link;
  *link = entry->next;
  free(entry);
}

/* A fork copies every runtime and binding, including tables other than the
 * caller's. Discard inherited entries without touching the kernel. */
static void process_children_current(ProcessChildren *children) {
  pid_t owner = getpid();
  if (children->owner != owner) {
    while (children->head) {
      process_forget(&children->head);
    }
    children->owner = owner;
  }
}

static void process_track(ProcessChildren *children, ProcessChild *entry, pid_t pid) {
  process_children_current(children);
  entry->pid = pid;
  entry->group = PROCESS_INHERITED;
  entry->next = children->head;
  children->head = entry;
}

static inline ProcessChild *process_owned(ProcessChildren *children, pid_t pid) {
  process_children_current(children);
  for (ProcessChild *entry = children->head; entry; entry = entry->next) {
    if (entry->pid == pid) {
      return entry;
    }
  }
  return NULL;
}

static void process_children_close(void *data) {
  ProcessChildren *children = data;
  process_children_current(children);
  while (children->head) {
    waitpid(children->head->pid, NULL, WNOHANG);
    process_forget(&children->head);
  }
  free(children);
}

/* Never pass a wildcard to the kernel. Scan all eligible children before
 * sleeping so a slow sibling cannot hide a completed one. */
static pid_t process_wait_usage(ProcessChildren *children, pid_t selector, int *status,
                                int options, struct rusage *usage) {
  process_children_current(children);
  if (options & ~(WNOHANG | WUNTRACED | WCONTINUED)) {
    errno = EINVAL;
    return -1;
  }
  if (selector == INT_MIN) {
    errno = ESRCH;
    return -1;
  }
  pid_t group = selector == 0 ? getpgrp() : -selector;
  for (;;) {
    int matched = 0;
    for (ProcessChild **link = &children->head; *link;) {
      pid_t pid = (*link)->pid;
      if ((selector > 0 && selector != pid) ||
          (selector <= 0 && selector != -1 && getpgid(pid) != group)) {
        link = &(*link)->next;
        continue;
      }
      int flags = selector > 0 ? options : options | WNOHANG;
      pid_t result =
          usage ? wait4(pid, status, flags, usage) : waitpid(pid, status, flags);
      if (result < 0) {
        if (errno != ECHILD) {
          return -1;
        }
        process_forget(link);
        continue;
      }
      if (result > 0) {
        if (WIFEXITED(*status) || WIFSIGNALED(*status)) {
          process_forget(link);
        }
        return result;
      }
      matched = 1;
      link = &(*link)->next;
    }
    if (!matched) {
      errno = ECHILD;
      return -1;
    }
    if (options & WNOHANG) {
      return 0;
    }
    const struct timespec delay = {0, 1000000};
    if (nanosleep(&delay, NULL)) {
      return -1;
    }
  }
}

static pid_t process_wait(ProcessChildren *children, pid_t selector, int *status,
                          int options) {
  return process_wait_usage(children, selector, status, options, NULL);
}
#endif
