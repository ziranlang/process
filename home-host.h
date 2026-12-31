#ifndef ZIRAN_PROCESS_HOME_HOST_H
#define ZIRAN_PROCESS_HOME_HOST_H

#include <errno.h>
#include <pwd.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/types.h>

/* The caller selects real or effective identity and handles HOME separately.
 * The returned bytes borrow *storage, which the caller frees after use. */
static inline const char *zx_process_account_home(uid_t uid, char **storage) {
  size_t capacity = 4096;
  *storage = NULL;
  for (;;) {
    struct passwd entry, *record = NULL;
    char *buffer = malloc(capacity);
    if (!buffer) {
      return NULL;
    }
    int error = getpwuid_r(uid, &entry, buffer, capacity, &record);
    if (error == 0 && record && record->pw_dir) {
      *storage = buffer;
      return record->pw_dir;
    }
    free(buffer);
    if (error != ERANGE || capacity > SIZE_MAX / 2) {
      return NULL;
    }
    capacity *= 2;
  }
}

#endif
