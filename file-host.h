#ifndef ZIRAN_PROCESS_FILE_HOST_H
#define ZIRAN_PROCESS_FILE_HOST_H

#include "zx/numeric_views.h"
#include "zx/runtime.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* File operations for command-line programs. Each request names one
   operation on real paths and answers {value} or {error} with the system
   error name, number, call and paths. Paths follow symbolic links as the
   named system call does. */
static ZxValue file_key(ZxRuntime *r, const char *name) {
  return zx_utf8(r, name);
}

static ZxValue file_reply(ZxRuntime *r, const char *name, ZxValue value) {
  ZxValue keys[] = {file_key(r, name)};
  return zx_object(r, keys, &value, 1);
}

static const char *file_error_name(int number) {
  static const struct {
    int number;
    const char *name;
  } names[] = {{EACCES, "EACCES"},   {EBADF, "EBADF"},
               {EBUSY, "EBUSY"},     {EEXIST, "EEXIST"},
               {EINVAL, "EINVAL"},   {EIO, "EIO"},
               {EISDIR, "EISDIR"},   {ELOOP, "ELOOP"},
               {EMFILE, "EMFILE"},   {ENAMETOOLONG, "ENAMETOOLONG"},
               {ENFILE, "ENFILE"},   {ENOENT, "ENOENT"},
               {ENOMEM, "ENOMEM"},   {ENOSPC, "ENOSPC"},
               {ENOTDIR, "ENOTDIR"}, {ENOTEMPTY, "ENOTEMPTY"},
               {EPERM, "EPERM"},     {EROFS, "EROFS"},
               {EXDEV, "EXDEV"}};

  for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
    if (names[i].number == number) {
      return names[i].name;
    }
  }
  return "EIO";
}

static ZxValue file_error(ZxRuntime *r, int number, const char *call, const char *path,
                          const char *destination) {
  ZxValue error = zx_object(r, NULL, NULL, 0);
  zx_set(r, error, file_key(r, "code"), zx_utf8(r, file_error_name(number)));
  zx_set(r, error, file_key(r, "errno"), zx_number(-(double)number));
  zx_set(r, error, file_key(r, "syscall"), zx_utf8(r, call));
  if (path) {
    zx_set(r, error, file_key(r, "path"), zx_utf8(r, path));
  }
  if (destination) {
    zx_set(r, error, file_key(r, "dest"), zx_utf8(r, destination));
  }
  return file_reply(r, "error", error);
}

static ZxValue file_done(ZxRuntime *r) {
  return file_reply(r, "value", zx_void());
}

/* A string field as UTF-8 without embedded NULs, or NULL. */
static char *file_text(ZxRuntime *r, ZxValue request, const char *name) {
  ZxValue value = zx_get(r, request, file_key(r, name));
  if (value.type != ZX_STRING) {
    return NULL;
  }
  size_t size = 0;
  char *text = zx_to_utf8_bytes(r, value, &size);
  if (text && strlen(text) != size) {
    free(text);
    return NULL;
  }
  return text;
}

static double file_number(ZxRuntime *r, ZxValue request, const char *name,
                          double fallback) {
  ZxValue value = zx_get(r, request, file_key(r, name));
  return value.type == ZX_NUMBER ? value.number : fallback;
}

static int file_flag(ZxRuntime *r, ZxValue request, const char *name) {
  ZxValue value = zx_get(r, request, file_key(r, name));
  return value.type == ZX_BOOLEAN && value.number != 0;
}

static ZxValue file_read(ZxRuntime *r, const char *path) {
  int fd = open(path, O_RDONLY | O_CLOEXEC);
  if (fd < 0) {
    return file_error(r, errno, "open", path, NULL);
  }
  size_t size = 0, capacity = 65536;
  unsigned char *bytes = malloc(capacity);
  int failure = bytes ? 0 : ENOMEM;
  while (!failure) {
    if (size == capacity) {
      unsigned char *grown =
          capacity > SIZE_MAX / 2 ? NULL : realloc(bytes, capacity * 2);
      if (!grown) {
        failure = ENOMEM;
        break;
      }
      bytes = grown;
      capacity *= 2;
    }
    ssize_t got = read(fd, bytes + size, capacity - size);
    if (got < 0 && errno == EINTR) {
      continue;
    }
    if (got < 0) {
      failure = errno;
    }
    if (got <= 0) {
      break;
    }
    size += (size_t)got;
  }
  close(fd);
  /* A failed read belongs to the open file and carries no path. */
  ZxValue result =
      failure ? file_error(r, failure, "read", NULL, NULL)
              : file_reply(r, "value", zx_numeric_array(r, ZX_TA_U8, bytes, size));
  free(bytes);
  return result;
}

/* Flags w, wx, a and ax as in fopen. New files take the mode less the umask. */
static ZxValue file_write(ZxRuntime *r, ZxValue request, const char *path) {
  char *flags = file_text(r, request, "flags");
  int kind = 0;
  size_t count = 0;
  const unsigned char *bytes =
      zx_numeric_elements(zx_get(r, request, file_key(r, "data")), &kind, &count);
  int append = flags && flags[0] == 'a';
  int exclusive = flags && flags[0] && flags[1] == 'x' && !flags[2];
  int valid = flags && (flags[0] == 'w' || append) && (!flags[1] || exclusive) &&
              (bytes || !count) && kind == ZX_TA_U8;
  free(flags);
  if (!valid) {
    return file_error(r, EINVAL, "open", path, NULL);
  }
  int options = O_WRONLY | O_CREAT | O_CLOEXEC | (append ? O_APPEND : O_TRUNC) |
                (exclusive ? O_EXCL : 0);
  int fd = open(path, options, (mode_t)file_number(r, request, "mode", 0666));
  if (fd < 0) {
    return file_error(r, errno, "open", path, NULL);
  }
  size_t written = 0;
  int failure = 0;
  while (written < count && !failure) {
    ssize_t put = write(fd, bytes + written, count - written);
    if (put < 0 && errno != EINTR) {
      failure = errno;
    } else if (put > 0) {
      written += (size_t)put;
    }
  }
  if (close(fd) && !failure) {
    failure = errno;
  }
  return failure ? file_error(r, failure, "write", path, NULL) : file_done(r);
}

/* Create each missing directory of the path. The value is the first one
   created, or undefined when the whole path already existed. */
static ZxValue file_make_directories(ZxRuntime *r, char *path, mode_t mode) {
  ZxValue first = zx_void();
  size_t length = strlen(path);
  for (size_t at = 1; at <= length; at++) {
    if ((path[at] != '/' && path[at]) || path[at - 1] == '/') {
      continue;
    }
    char saved = path[at];
    path[at] = 0;
    int made = !mkdir(path, mode);
    int failure = made ? 0 : errno;
    struct stat info;
    if (failure == EEXIST) {
      int directory = !stat(path, &info) && S_ISDIR(info.st_mode);
      failure = directory ? 0 : at == length ? EEXIST : ENOTDIR;
    }
    if (failure) {
      ZxValue error = file_error(r, failure, "mkdir", path, NULL);
      path[at] = saved;
      return error;
    }
    if (made && first.type == ZX_VOID) {
      first = zx_utf8(r, path);
    }
    path[at] = saved;
  }
  return file_reply(r, "value", first);
}

static int file_remove_tree(const char *path, char **failed) {
  struct stat info;
  if (lstat(path, &info)) {
    *failed = strdup(path);
    return errno;
  }
  if (!S_ISDIR(info.st_mode)) {
    if (unlink(path)) {
      *failed = strdup(path);
      return errno;
    }
    return 0;
  }
  DIR *directory = opendir(path);
  if (!directory) {
    *failed = strdup(path);
    return errno;
  }
  int failure = 0;
  struct dirent *entry;
  while (!failure && (entry = readdir(directory))) {
    if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) {
      continue;
    }
    size_t size = strlen(path) + strlen(entry->d_name) + 2;
    char *child = malloc(size);
    if (!child) {
      failure = ENOMEM;
      break;
    }
    snprintf(child, size, "%s/%s", path, entry->d_name);
    failure = file_remove_tree(child, failed);
    free(child);
  }
  closedir(directory);
  if (!failure && rmdir(path)) {
    *failed = strdup(path);
    failure = errno;
  }
  return failure;
}

/* A missing path is an error unless force is set. A directory needs
   recursive, and its failure names the entry that could not be removed. */
static ZxValue file_remove(ZxRuntime *r, ZxValue request, const char *path) {
  struct stat info;
  if (lstat(path, &info)) {
    return errno == ENOENT && file_flag(r, request, "force")
               ? file_done(r)
               : file_error(r, errno, "lstat", path, NULL);
  }
  if (!S_ISDIR(info.st_mode)) {
    return unlink(path) ? file_error(r, errno, "unlink", path, NULL) : file_done(r);
  }
  if (!file_flag(r, request, "recursive")) {
    return file_error(r, EISDIR, "rm", path, NULL);
  }
  char *failed = NULL;
  int failure = file_remove_tree(path, &failed);
  ZxValue result = failure ? file_error(r, failure, "rm", failed ? failed : path, NULL)
                           : file_done(r);
  free(failed);
  return result;
}

static double file_time(struct timespec time) {
  return (double)time.tv_sec * 1000 + (double)time.tv_nsec / 1e6;
}

static ZxValue file_status(ZxRuntime *r, const char *path, int follow) {
  struct stat info;
  if (follow ? stat(path, &info) : lstat(path, &info)) {
    return file_error(r, errno, follow ? "stat" : "lstat", path, NULL);
  }
  const char *names[] = {"dev",  "ino",     "mode",   "nlink",   "uid",     "gid",
                         "size", "blksize", "blocks", "atimeMs", "mtimeMs", "ctimeMs"};
  double numbers[] = {
      (double)info.st_dev,     (double)info.st_ino,     (double)info.st_mode,
      (double)info.st_nlink,   (double)info.st_uid,     (double)info.st_gid,
      (double)info.st_size,    (double)info.st_blksize, (double)info.st_blocks,
      file_time(info.st_atim), file_time(info.st_mtim), file_time(info.st_ctim)};
  ZxValue result = zx_object(r, NULL, NULL, 0);
  for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
    zx_set(r, result, file_key(r, names[i]), zx_number(numbers[i]));
  }
  return file_reply(r, "value", result);
}

/* Entry names in directory order with each entry's type: file, directory,
   link or other. */
static ZxValue file_list(ZxRuntime *r, const char *path) {
  DIR *directory = opendir(path);
  if (!directory) {
    return file_error(r, errno, "scandir", path, NULL);
  }
  ZxValue names = zx_array(r, NULL, 0), kinds = zx_array(r, NULL, 0);
  size_t count = 0;
  struct dirent *entry;
  while ((entry = readdir(directory))) {
    if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) {
      continue;
    }
    struct stat info;
    const char *kind = "other";
    if (!fstatat(dirfd(directory), entry->d_name, &info, AT_SYMLINK_NOFOLLOW)) {
      kind = S_ISREG(info.st_mode)   ? "file"
             : S_ISDIR(info.st_mode) ? "directory"
             : S_ISLNK(info.st_mode) ? "link"
                                     : "other";
    }
    zx_set(r, names, zx_number((double)count), zx_utf8(r, entry->d_name));
    zx_set(r, kinds, zx_number((double)count++), zx_utf8(r, kind));
  }
  closedir(directory);
  ZxValue keys[] = {file_key(r, "names"), file_key(r, "kinds")};
  ZxValue values[] = {names, kinds};
  return file_reply(r, "value", zx_object(r, keys, values, 2));
}

static ZxValue process_file(ZxRuntime *r, ZxValue request, const char *operation) {
  char *path = file_text(r, request, "path");
  if (!path) {
    zx_error("file request needs a path");
  }
  ZxValue result;
  if (!strcmp(operation, "read")) {
    result = file_read(r, path);
  } else if (!strcmp(operation, "write")) {
    result = file_write(r, request, path);
  } else if (!strcmp(operation, "rename")) {
    char *to = file_text(r, request, "to");
    if (!to) {
      free(path);
      zx_error("rename needs a destination");
    }
    result = rename(path, to) ? file_error(r, errno, "rename", path, to) : file_done(r);
    free(to);
  } else if (!strcmp(operation, "unlink")) {
    result = unlink(path) ? file_error(r, errno, "unlink", path, NULL) : file_done(r);
  } else if (!strcmp(operation, "rm")) {
    result = file_remove(r, request, path);
  } else if (!strcmp(operation, "mkdir")) {
    mode_t mode = (mode_t)file_number(r, request, "mode", 0777);
    if (file_flag(r, request, "recursive")) {
      result = file_make_directories(r, path, mode);
    } else {
      result =
          mkdir(path, mode) ? file_error(r, errno, "mkdir", path, NULL) : file_done(r);
    }
  } else if (!strcmp(operation, "stat") || !strcmp(operation, "lstat")) {
    result = file_status(r, path, operation[0] == 's');
  } else if (!strcmp(operation, "readdir")) {
    result = file_list(r, path);
  } else if (!strcmp(operation, "chmod")) {
    result = chmod(path, (mode_t)file_number(r, request, "mode", 0))
                 ? file_error(r, errno, "chmod", path, NULL)
                 : file_done(r);
  } else if (!strcmp(operation, "access")) {
    result = access(path, (int)file_number(r, request, "mode", F_OK))
                 ? file_error(r, errno, "access", path, NULL)
                 : file_done(r);
  } else {
    free(path);
    zx_error("unknown file operation %s", operation);
  }
  free(path);
  return result;
}

#endif
