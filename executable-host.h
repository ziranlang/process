#ifndef ZIRAN_PROCESS_EXECUTABLE_HOST_H
#define ZIRAN_PROCESS_EXECUTABLE_HOST_H

#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static inline int zx_process_executable(const char *path) {
  struct stat info;
  return !stat(path, &info) && S_ISREG(info.st_mode) && !access(path, X_OK);
}

typedef int (*ZxExecutableVisitor)(const char *path, void *context);

/* Join a relative component sequence to a supplied working or home directory.
 * Retain .. because an earlier component may be a symbolic link. */
static inline size_t zx_executable_components(char *out, size_t used, const char *p,
                                              size_t n) {
  for (size_t i = 0; i < n;) {
    size_t start = i;
    while (i < n && p[i] != '/') {
      ++i;
    }
    size_t len = i - start;
    if (len && !(len == 1 && p[start] == '.')) {
      if (used && out[used - 1] != '/') {
        out[used++] = '/';
      }
      memcpy(out + used, p + start, len);
      used += len;
    }
    if (i < n) {
      ++i;
    }
  }
  return used;
}

/* Visit executable regular files in PATH order, including duplicate matches.
 * The visitor borrows each path and can return nonzero to stop. NULL paths
 * means no search list, while an empty field searches the current directory.
 * Return zero on completion or an errno value for invalid input/allocation. */
static inline int zx_process_find_executables(const char *name, const char *paths,
                                              const char *cwd, const char *home,
                                              ZxExecutableVisitor visit, void *ctx) {
  if (!name || !visit) {
    return EINVAL;
  }
  size_t n = strlen(name);
  if (n > SIZE_MAX - 3) {
    return ENOMEM;
  }
  const char *slash = strchr(name, '/');
  if (cwd && slash) {
    const char *tail = slash;
    while (*tail == '/') {
      ++tail;
    }
    while (tail[0] == '.' && (tail[1] == '/' || !tail[1])) {
      ++tail;
      while (*tail == '/') {
        ++tail;
      }
    }
    if (*tail) {
      if (*name == '/') {
        if (zx_process_executable(name)) {
          visit(name, ctx);
        }
        return 0;
      }
      size_t base = strlen(cwd);
      if (base > SIZE_MAX - n - 2) {
        return ENOMEM;
      }
      char *out = malloc(base + n + 2);
      if (!out) {
        return ENOMEM;
      }
      memcpy(out, cwd, base);
      out[zx_executable_components(out, base, name, n)] = 0;
      if (zx_process_executable(out)) {
        visit(out, ctx);
      }
      free(out);
      return 0;
    }
  }
  if (!paths) {
    return ENOENT;
  }
  size_t h = home ? strlen(home) : 0;
  const char *p = paths;
  for (;;) {
    const char *end = strchr(p, ':');
    size_t len = end ? (size_t)(end - p) : strlen(p);
    int expand = h && len && p[0] == '~' && (len == 1 || p[1] == '/');
    size_t prefix = expand ? h : 0;
    if (len > SIZE_MAX - n - 3 || prefix > SIZE_MAX - n - 3 - len) {
      return ENOMEM;
    }
    char *out = malloc(prefix + len + n + 3);
    if (!out) {
      return ENOMEM;
    }
    size_t used = 0;
    if (*name != '/') {
      if (expand) {
        memcpy(out, home, h);
        used = zx_executable_components(out, h, p + 1, len - 1);
      } else {
        memcpy(out, p, len);
        used = len;
      }
      if (used && out[used - 1] != '/') {
        out[used++] = '/';
      }
    }
    memcpy(out + used, name, n + 1);
    int stop = zx_process_executable(out) && visit(out, ctx);
    free(out);
    if (stop || !end) {
      return 0;
    }
    p = end + 1;
  }
}
#endif
