#ifndef ZIRAN_PROCESS_FILE_HOST_H
#define ZIRAN_PROCESS_FILE_HOST_H

#include "realpath-host.h"
#include "zx/numeric_views.h"
#include "zx/runtime.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#if defined(__linux__) && !defined(__ANDROID__)
#include <sys/syscall.h>
#endif
#include <sys/vfs.h>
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
               {EXDEV, "EXDEV"},     {EFBIG, "EFBIG"},
               {ENOSYS, "ENOSYS"}, {EOPNOTSUPP, "EOPNOTSUPP"},
               {ENOMSG, "ENOMSG"}, {E2BIG, "E2BIG"},
               {EOVERFLOW, "EOVERFLOW"}};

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

static ZxValue file_read(ZxRuntime *r, const char *path, int byte_string, int regular) {
  int fd = open(path, O_RDONLY | O_CLOEXEC | (regular ? O_NOFOLLOW | O_NONBLOCK : 0));
  if (fd < 0) {
    return file_error(r, errno, "open", path, NULL);
  }
  if (regular) {
    struct stat info;
    int error = fstat(fd, &info) ? errno : !S_ISREG(info.st_mode) ? EINVAL : 0;
    if (error) {
      close(fd);
      return file_error(r, error, "read", path, NULL);
    }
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
              : file_reply(r, "value",
                           byte_string ? zx_byte_string(r, (const char *)bytes, size)
                                       : zx_numeric_array(r, ZX_TA_U8, bytes, size));
  free(bytes);
  return result;
}

/* Flags w, wx, a and ax as in fopen. New files take the mode less the umask. */
static ZxValue file_write(ZxRuntime *r, ZxValue request, const char *path) {
  char *flags = file_text(r, request, "flags");
  int kind = 0;
  size_t count = 0;
  ZxValue data = zx_get(r, request, file_key(r, "data"));
  const unsigned char *bytes = (const unsigned char *)zx_byte_view(r, data);
  if (bytes) {
    count = data.heap->length;
    kind = ZX_TA_U8;
  } else {
    bytes = zx_numeric_elements(data, &kind, &count);
  }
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

static ZxValue file_stats(ZxRuntime *r, struct stat info) {
  const struct {
    const char *name;
    double value;
  } fields[] = {{"dev", (double)info.st_dev},
                {"ino", (double)info.st_ino},
                {"mode", (double)info.st_mode},
                {"nlink", (double)info.st_nlink},
                {"uid", (double)info.st_uid},
                {"gid", (double)info.st_gid},
                {"size", (double)info.st_size},
                {"blksize", (double)info.st_blksize},
                {"blocks", (double)info.st_blocks},
                {"atimeMs", file_time(info.st_atim)},
                {"mtimeMs", file_time(info.st_mtim)},
                {"ctimeMs", file_time(info.st_ctim)},
                {"atimeSec", (double)info.st_atim.tv_sec},
                {"atimeNs", (double)info.st_atim.tv_nsec},
                {"mtimeSec", (double)info.st_mtim.tv_sec},
                {"mtimeNs", (double)info.st_mtim.tv_nsec},
                {"ctimeSec", (double)info.st_ctim.tv_sec},
                {"ctimeNs", (double)info.st_ctim.tv_nsec},
                {"rdev", (double)info.st_rdev}};

  ZxValue result = zx_object(r, NULL, NULL, 0);
  for (size_t i = 0; i < sizeof fields / sizeof *fields; i++) {
    zx_set(r, result, file_key(r, fields[i].name), zx_number(fields[i].value));
  }
  return file_reply(r, "value", result);
}

/* Linux x86-64 seccomp filters can permit stat and fstat separately from
 * newfstatat. Use the requested syscall on this matching kernel stat ABI. */
static int file_metadata(int fd, const char *path, struct stat *info) {
#if defined(__linux__) && defined(__x86_64__) && defined(__LP64__) && defined(SYS_stat) && \
    defined(SYS_fstat) && !defined(__ANDROID__)
  return (int)(path ? syscall(SYS_stat, path, info) : syscall(SYS_fstat, fd, info));
#else
  return path ? stat(path, info) : fstat(fd, info);
#endif
}

static ZxValue file_status(ZxRuntime *r, const char *path, int follow) {
  struct stat info;
  if (follow ? file_metadata(-1, path, &info) : lstat(path, &info)) {
    return file_error(r, errno, follow ? "stat" : "lstat", path, NULL);
  }
  return file_stats(r, info);
}

static ZxValue file_space(ZxRuntime *r, const char *path) {
  struct statfs info;
  if (statfs(path, &info)) {
    return file_error(r, errno, "statfs", path, NULL);
  }
  const char *names[] = {"type",   "bsize", "blocks", "bfree",
                         "bavail", "files", "ffree"};
  double values[] = {(double)info.f_type,  (double)info.f_bsize,  (double)info.f_blocks,
                     (double)info.f_bfree, (double)info.f_bavail, (double)info.f_files,
                     (double)info.f_ffree};
  ZxValue result = zx_object(r, NULL, NULL, 0);
  for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
    zx_set(r, result, file_key(r, names[i]), zx_number(values[i]));
  }
  return file_reply(r, "value", result);
}

static ZxValue file_open(ZxRuntime *r, ZxValue request, const char *path) {
  static const struct {
    const char *name;
    int bits;
  } modes[] = {{"r", O_RDONLY},
               {"r+", O_RDWR},
               {"rs", O_RDONLY | O_SYNC},
               {"rs+", O_RDWR | O_SYNC},
               {"w", O_WRONLY | O_CREAT | O_TRUNC},
               {"w+", O_RDWR | O_CREAT | O_TRUNC},
               {"wx", O_WRONLY | O_CREAT | O_TRUNC | O_EXCL},
               {"wx+", O_RDWR | O_CREAT | O_TRUNC | O_EXCL},
               {"a", O_WRONLY | O_CREAT | O_APPEND},
               {"a+", O_RDWR | O_CREAT | O_APPEND},
               {"ax", O_WRONLY | O_CREAT | O_APPEND | O_EXCL},
               {"ax+", O_RDWR | O_CREAT | O_APPEND | O_EXCL}};

  double bits = file_number(r, request, "flags", -1);
  char *flags = file_text(r, request, "flags");
  if (flags) {
    for (size_t i = 0; i < sizeof modes / sizeof *modes; i++) {
      if (!strcmp(flags, modes[i].name)) {
        bits = modes[i].bits;
        break;
      }
    }
    free(flags);
  }
  double mode = file_number(r, request, "mode", 0666);
  if (!(bits >= 0 && bits <= INT_MAX && bits == floor(bits) && mode >= 0 &&
        mode <= UINT_MAX && mode == floor(mode))) {
    return file_error(r, EINVAL, "open", path, NULL);
  }
  int fd = open(path, (int)bits | O_CLOEXEC, (mode_t)mode);
  return fd < 0 ? file_error(r, errno, "open", path, NULL)
                : file_reply(r, "value", zx_number(fd));
}

#include "directory-host.h"
#include "pcm-host.h"

/* Positioned operations leave the descriptor's current offset untouched. */
static ZxValue file_descriptor_io(ZxRuntime *r, ZxValue request, const char *call, int fd) {
#if defined(__linux__) && !defined(__ANDROID__)
  if (!strcmp(call, "pcm")) return file_pcm(r, request, fd);
#endif
  if (!strcmp(call, "getdents64") || !strcmp(call, "dirseek")) {
    return file_directory(r, request, call, fd);
  }
  if (!strcmp(call, "close") || !strcmp(call, "fsync")) {
    int error = !strcmp(call, "close") ? close(fd) : fsync(fd);
    return error ? file_error(r, errno, call, NULL, NULL) : file_done(r);
  }
  if (!strcmp(call, "ftruncate")) {
    double length = file_number(r, request, "length", -1);
    if (!(length >= 0 && length == floor(length))) {
      return file_error(r, EINVAL, call, NULL, NULL);
    }
    if (length > 9007199254740991.0 || (sizeof(off_t) == 4 && length > INT32_MAX)) {
      return file_error(r, EOVERFLOW, call, NULL, NULL);
    }
    int status;
    do {
      status = ftruncate(fd, (off_t)length);
    } while (status < 0 && errno == EINTR);
    return status ? file_error(r, errno, call, NULL, NULL) : file_done(r);
  }
  /* Query this open file description without moving it. Other appenders can
     change the file size independently of this writer's last offset. */
  if (!strcmp(call, "tell")) {
    off_t pos = lseek(fd, 0, SEEK_CUR);
    if (pos < 0) {
      return file_error(r, errno, call, NULL, NULL);
    }
    if ((double)pos > 9007199254740991.0) {
      return file_error(r, EOVERFLOW, call, NULL, NULL);
    }
    return file_reply(r, "value", zx_number((double)pos));
  }
  if (!strcmp(call, "fstat")) {
    struct stat info;
    return file_metadata(fd, NULL, &info) ? file_error(r, errno, call, NULL, NULL)
                                          : file_stats(r, info);
  }
  int binary = !strcmp(call, "readBytes");
  int reading = binary || !strcmp(call, "read");
  if (!reading && strcmp(call, "write")) {
    return file_error(r, EINVAL, call, NULL, NULL);
  }
  double pos = file_number(r, request, "position", -1);
  double length = file_number(r, request, "length", 0);
  if (!(pos >= -1 && pos <= 9007199254740991.0 && pos == floor(pos) && length >= 0 &&
        length <= UINT_MAX && length == floor(length))) {
    return file_error(r, EINVAL, call, NULL, NULL);
  }
  /* File snapshots use bounded, positioned binary reads. Never drain a
   * stream or change its cursor while initializing a mapping. */
  if (binary) {
    struct stat info;
    if (pos < 0 || length > 65536) return file_error(r, EINVAL, call, NULL, NULL);
    if (fstat(fd, &info)) return file_error(r, errno, call, NULL, NULL);
    if (!S_ISREG(info.st_mode)) return file_error(r, ENODEV, call, NULL, NULL);
  }
  size_t count = (size_t)length;
  unsigned char *output = NULL;
  const unsigned char *input = NULL;
  if (reading) {
    output = malloc(count ? count : 1);
    if (!output) {
      return file_error(r, ENOMEM, call, NULL, NULL);
    }
  } else {
    int kind = 0;
    size_t size = 0;
    input = zx_numeric_elements(zx_get(r, request, file_key(r, "data")), &kind, &size);
    double offset = file_number(r, request, "offset", 0);
    if (kind != ZX_TA_U8 || count > size ||
        !(offset >= 0 && offset <= (double)(size - count) && offset == floor(offset)) ||
        (count && !input)) {
      return file_error(r, EINVAL, call, NULL, NULL);
    }
    if (count) {
      input += (size_t)offset;
    }
  }
  ssize_t n;
  do {
    if (reading) {
      n = pos < 0 ? read(fd, output, count) : pread(fd, output, count, (off_t)pos);
    } else {
      n = pos < 0 ? write(fd, input, count) : pwrite(fd, input, count, (off_t)pos);
    }
  } while (n < 0 && errno == EINTR);
  ZxValue result =
      n < 0 ? file_error(r, errno, call, NULL, NULL)
            : file_reply(r, "value",
                         binary ? zx_byte_string(r, (const char *)output, (size_t)n)
                         : reading ? zx_numeric_array(r, ZX_TA_U8, output, (size_t)n)
                                 : zx_number((double)n));
  free(output);
  return result;
}

static ZxValue file_descriptor(ZxRuntime *r, ZxValue request, const char *call) {
  double number = file_number(r, request, "fd", -1);
  if (!(number >= 0 && number <= INT_MAX && number == floor(number))) {
    return file_error(r, EBADF, call, NULL, NULL);
  }
  return file_descriptor_io(r, request, call, (int)number);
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

#include "path-host.h"
#include "descriptor-ops.h"

static ZxValue process_file(ZxRuntime *r, ZxValue request, const char *operation) {
  if (!strncmp(operation, "sandbox:", 8)) {
    return file_error(r, ENOSYS, operation, NULL, NULL);
  }
  if (!strncmp(operation, "fd:", 3)) {
    return file_descriptor(r, request, operation + 3);
  }
  if (!strcmp(operation, "memfd_create")) {
    double flags = file_number(r, request, "flags", 0);
    char *name = file_text(r, request, "name");
    if (!name || !(flags >= 0 && flags <= 3 && flags == floor(flags))) {
      free(name);
      return file_error(r, EINVAL, operation, NULL, NULL);
    }
    int fd = process_memfd(name, (unsigned)flags);
    int error = errno;
    free(name);
    return fd < 0 ? file_error(r, error, operation, NULL, NULL)
                  : file_reply(r, "value", zx_number(fd));
  }
  if (!strcmp(operation, "pipe")) {
    int fds[2];
    if (process_pipe(fds)) {
      return file_error(r, errno, "pipe", NULL, NULL);
    }
    ZxValue ends[] = {zx_number(fds[0]), zx_number(fds[1])};
    return file_reply(r, "value", zx_array(r, ends, 2));
  }
  if (!strcmp(operation, "constants")) {
    ZxValue result = zx_object(r, NULL, NULL, 0);
    zx_set(r, result, file_key(r, "O_RDWR"), zx_number(O_RDWR));
    zx_set(r, result, file_key(r, "O_CREAT"), zx_number(O_CREAT));
    return file_reply(r, "value", result);
  }
  char *path = file_text(r, request, "path");
  if (!path) {
    zx_error("file request needs a path");
  }
  ZxValue result;
  if (!strcmp(operation, "beneath")) {
    double fd = file_number(r, request, "fd", -1);
    if (!(fd >= 0 && fd <= INT_MAX && fd == floor(fd))) {
      result = file_error(r, EBADF, "open", path, NULL);
    } else {
      int opened = process_open_beneath((int)fd, path);
      result = opened < 0 ? file_error(r, errno, "open", path, NULL)
                          : file_reply(r, "value", zx_number(opened));
    }
  } else if (!strcmp(operation, "open")) {
    result = file_open(r, request, path);
  } else if (!strcmp(operation, "statfs")) {
    result = file_space(r, path);
  } else if (!strcmp(operation, "read")) {
    result = file_read(r, path, file_flag(r, request, "byteString"),
                       file_flag(r, request, "regular"));
  } else if (!strcmp(operation, "realpath")) {
    char *resolved = zx_process_realpath(path);
    result = resolved ? file_reply(r, "value", zx_utf8(r, resolved))
                      : file_error(r, errno, "realpath", path, NULL);
    free(resolved);
  } else if (!strcmp(operation, "write")) {
    result = file_write(r, request, path);
  } else if (!strcmp(operation, "rename")) {
    char *to = file_text(r, request, "to");
    if (!to) {
      free(path);
      zx_error("rename needs a destination");
    }
    /* The Linux assembly guest uses the *at calls under seccomp. Keep the
     * same operation in the host, including when the base is AT_FDCWD. */
    result = renameat(AT_FDCWD, path, AT_FDCWD, to)
                 ? file_error(r, errno, "rename", path, to)
                 : file_done(r);
    free(to);
  } else if (!strcmp(operation, "unlink") || !strcmp(operation, "rmdir")) {
    int flags = !strcmp(operation, "rmdir") ? AT_REMOVEDIR : 0;
    result = unlinkat(AT_FDCWD, path, flags)
                 ? file_error(r, errno, operation, path, NULL)
                 : file_done(r);
  } else if (!strcmp(operation, "rm")) {
    result = file_remove(r, request, path);
  } else if (!strcmp(operation, "mkdir")) {
    mode_t mode = (mode_t)file_number(r, request, "mode", 0777);
    if (file_flag(r, request, "recursive")) {
      result = file_make_directories(r, path, mode);
    } else {
      result = mkdirat(AT_FDCWD, path, mode) ? file_error(r, errno, "mkdir", path, NULL)
                                             : file_done(r);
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
    result = file_path_operation(r, request, operation, path);
  }
  free(path);
  return result;
}

#endif
