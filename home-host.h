#ifndef ZIRAN_PROCESS_HOME_HOST_H
#define ZIRAN_PROCESS_HOME_HOST_H

#include <errno.h>
#include <pwd.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/types.h>

/* Select the real or effective user at the call site. On success the fields
 * in entry borrow *storage. Free it once all fields have been consumed. */
static inline int zx_process_account(uid_t uid, struct passwd *entry, char **storage) {
  size_t capacity = 4096;
  *storage = NULL;
  for (;;) {
    struct passwd *record = NULL;
    char *buffer = malloc(capacity);
    if (!buffer) {
      return 0;
    }
    int error = getpwuid_r(uid, entry, buffer, capacity, &record);
    if (error == 0 && record) {
      *storage = buffer;
      return 1;
    }
    free(buffer);
    if (error != ERANGE || capacity > SIZE_MAX / 2) {
      return 0;
    }
    capacity *= 2;
  }
}

static inline const char *zx_process_account_home(uid_t uid, char **storage) {
  struct passwd entry;
  return zx_process_account(uid, &entry, storage) ? entry.pw_dir : NULL;
}

#endif
