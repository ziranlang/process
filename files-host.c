#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "io-internal.h"
#include <fcntl.h>
#include <inttypes.h>
#include <sys/stat.h>
#include <unistd.h>
#ifndef __EMSCRIPTEN__
#include <pthread.h>
#include <sys/file.h>
#include <sys/syscall.h>
#endif

static int same_file(const struct stat *a, const struct stat *b) {
  return a->st_dev == b->st_dev && a->st_ino == b->st_ino && a->st_size == b->st_size &&
         a->st_mtim.tv_sec == b->st_mtim.tv_sec &&
         a->st_mtim.tv_nsec == b->st_mtim.tv_nsec &&
         a->st_ctim.tv_sec == b->st_ctim.tv_sec &&
         a->st_ctim.tv_nsec == b->st_ctim.tv_nsec;
}

static void wipe_bytes(void *bytes, size_t length) {
  volatile unsigned char *p = bytes;
  while (length--) {
    *p++ = 0;
  }
}

static int sync_fd(int fd) {
  int result;
  do {
    result = fsync(fd);
  } while (result < 0 && errno == EINTR);
  return result;
}

static int write_all(int fd, const unsigned char *bytes, size_t length) {
  while (length) {
    ssize_t wrote = write(fd, bytes, length);
    if (wrote < 0 && errno == EINTR) {
      continue;
    }
    if (wrote <= 0) {
      if (!wrote) {
        errno = EIO;
      }
      return -1;
    }
    bytes += wrote;
    length -= (size_t)wrote;
  }
  return 0;
}

static ZxValue read_regular(ZxRuntime *r, ZxValue self, const ZxValue *args,
                            size_t count) {
  (void)self;
  size_t limit = io_limit(r, args, count, 1, "readRegular", PROCESS_IO_LIMIT);
  int follow = io_follow(r, args, count, 2, "readRegular");
  char *path = io_string(r, args, count, 0, "readRegular");
  int fd = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOCTTY |
                          (follow ? 0 : O_NOFOLLOW));
  int error = errno;
  free(path);
  if (fd < 0) {
    if (error == ENOENT) {
      return zx_null();
    }
    io_errno(r, "readRegular", error);
  }
  struct stat before, after;
  error = fstat(fd, &before) ? errno : 0;
  if (!error && (!S_ISREG(before.st_mode) || before.st_size < 0 ||
                 (uint64_t)before.st_size > limit)) {
    error = EINVAL;
  }
  size_t size = error ? 0 : (size_t)before.st_size;
  unsigned char *bytes = error ? NULL : malloc(size + 1);
  if (!error && !bytes) {
    error = ENOMEM;
  }
  size_t used = 0;
  while (!error && used <= size) {
    ssize_t got = read(fd, bytes + used, size + 1 - used);
    if (got < 0 && errno == EINTR) {
      continue;
    }
    if (got < 0) {
      error = errno;
      break;
    }
    if (!got) {
      break;
    }
    used += (size_t)got;
    if (used > size) {
      error = EIO;
    }
  }
  if (!error && (used != size || fstat(fd, &after) || !same_file(&before, &after))) {
    error = EIO;
  }
  if (close(fd) && !error) {
    error = errno;
  }
  ZxValue value = error ? zx_void() : zx_numeric_array(r, ZX_TA_U8, bytes, size);
  if (bytes) {
    wipe_bytes(bytes, size + 1);
    free(bytes);
  }
  if (error) {
    io_errno(r, "readRegular", error);
  }
  return value;
}

static ZxValue read_descriptor(ZxRuntime *r, ZxValue self, const ZxValue *args,
                               size_t count) {
  (void)self;
  size_t fd = io_limit(r, args, count, 0, "readDescriptor", 2147483647);
  size_t limit = io_limit(r, args, count, 1, "readDescriptor", PROCESS_IO_LIMIT);
  unsigned char *bytes = malloc(limit + 1);
  if (!bytes) {
    io_errno(r, "readDescriptor", ENOMEM);
  }
  size_t used = 0;
  int error = 0;
  while (used <= limit) {
    ssize_t got = read((int)fd, bytes + used, limit + 1 - used);
    if (got < 0 && errno == EINTR) {
      continue;
    }
    if (got < 0) {
      error = errno;
      break;
    }
    if (!got) {
      break;
    }
    used += (size_t)got;
    if (used > limit) {
      error = EFBIG;
      break;
    }
  }
  ZxValue value = error ? zx_void() : zx_numeric_array(r, ZX_TA_U8, bytes, used);
  wipe_bytes(bytes, limit + 1);
  free(bytes);
  if (error) {
    io_errno(r, "readDescriptor", error);
  }
  return value;
}

static ZxValue read_into(ZxRuntime *r, ZxValue self, const ZxValue *args,
                         size_t count) {
  (void)self;
  size_t fd = io_limit(r, args, count, 0, "readInto", 2147483647);
  int kind = 0;
  size_t size = 0;
  /* The synchronous call retains the caller's mutable view throughout read. */
  unsigned char *bytes =
      count > 1 ? (unsigned char *)zx_numeric_elements(args[1], &kind, &size) : NULL;
  if (kind != ZX_TA_U8 || (!bytes && size)) {
    io_fail(r, "readInto", "expected Uint8Array");
  }
  size_t offset = io_limit(r, args, count, 2, "readInto", size);
  size_t limit = size - offset < PROCESS_IO_LIMIT ? size - offset : PROCESS_IO_LIMIT;
  size_t length = io_limit(r, args, count, 3, "readInto", limit);
  ssize_t got;
  do {
    got = read((int)fd, bytes ? bytes + offset : NULL, length);
  } while (got < 0 && errno == EINTR);
  if (got < 0) {
    io_errno(r, "readInto", errno);
  }
  return zx_number((double)got);
}

static ZxValue decimal(ZxRuntime *r, uintmax_t value) {
  char text[64];
  snprintf(text, sizeof text, "%" PRIuMAX, value);
  return zx_utf8(r, text);
}

/* Canonical signed nanoseconds, including pre-epoch timestamps, without a
   double or an overflowing seconds*1e9 intermediate. */
static ZxValue timestamp(ZxRuntime *r, struct timespec time) {
  char text[96];
  if (time.tv_sec >= 0) {
    snprintf(text, sizeof text, "%" PRIuMAX "%09ld", (uintmax_t)time.tv_sec,
             time.tv_nsec);
  } else {
    uintmax_t seconds = (uintmax_t)(-(time.tv_sec + 1));
    long nanos = 1000000000L - time.tv_nsec;
    if (nanos == 1000000000L) {
      seconds++;
      nanos = 0;
    }
    snprintf(text, sizeof text, "-%" PRIuMAX "%09ld", seconds, nanos);
  }
  char *digits = text + (text[0] == '-');
  while (digits[0] == '0' && digits[1]) {
    memmove(digits, digits + 1, strlen(digits));
  }
  return zx_utf8(r, text);
}

static ZxValue file_snapshot(ZxRuntime *r, struct stat info) {
  if (info.st_size < 0 || (uint64_t)info.st_size > UINT64_C(9007199254740991)) {
    io_fail(r, "snapshot", "file size is not a safe integer");
  }
  const char *kind = S_ISREG(info.st_mode)   ? "file"
                     : S_ISDIR(info.st_mode) ? "directory"
                     : S_ISLNK(info.st_mode) ? "symlink"
                                             : "other";
  ZxValue keys[] = {zx_utf8(r, "device"),  zx_utf8(r, "inode"), zx_utf8(r, "modified"),
                    zx_utf8(r, "changed"), zx_utf8(r, "size"),  zx_utf8(r, "mode"),
                    zx_utf8(r, "kind")};
  ZxValue values[] = {decimal(r, info.st_dev),
                      decimal(r, info.st_ino),
                      timestamp(r, info.st_mtim),
                      timestamp(r, info.st_ctim),
                      zx_number((double)info.st_size),
                      zx_number(info.st_mode & 07777),
                      zx_utf8(r, kind)};
  return zx_object(r, keys, values, 7);
}

static ZxValue snapshot(ZxRuntime *r, ZxValue self, const ZxValue *args, size_t count) {
  (void)self;
  int follow = io_follow(r, args, count, 1, "snapshot");
  char *path = io_string(r, args, count, 0, "snapshot");
  struct stat info;
  int status = follow ? stat(path, &info) : lstat(path, &info), error = errno;
  free(path);
  if (status) {
    if (error == ENOENT) {
      return zx_null();
    }
    io_errno(r, "snapshot", error);
  }
  return file_snapshot(r, info);
}

typedef struct {
  int fd;
  struct stat original;
} RegularFile;

static void regular_release(RegularFile *file) {
  if (file->fd >= 0) {
    close(file->fd);
    file->fd = -1;
  }
}

static void regular_finalize(void *data) {
  RegularFile *file = data;
  regular_release(file);
  free(file);
}

static const ZxClass regular_class = {.name = "RegularFile",
                                      .finalize = regular_finalize};

static RegularFile *regular_checked(ZxRuntime *r, const ZxValue *args, size_t count) {
  RegularFile *file = zx_check_userdata(args, count, 0, &regular_class, "regularFile");
  if (file->fd < 0) {
    io_fail(r, "regularFile", "file is closed");
  }
  struct stat current;
  if (fstat(file->fd, &current) || !same_file(&current, &file->original)) {
    regular_release(file);
    io_fail(r, "regularFile", "file changed");
  }
  return file;
}

static ZxValue regular_close(ZxRuntime *r, ZxValue self, const ZxValue *args,
                             size_t count) {
  (void)r;
  (void)self;
  regular_release(
      zx_check_userdata(args, count, 0, &regular_class, "regularFile.close"));
  return zx_void();
}

static ZxValue regular_snapshot(ZxRuntime *r, ZxValue self, const ZxValue *args,
                                size_t count) {
  (void)self;
  return file_snapshot(r, regular_checked(r, args, count)->original);
}

static ZxValue regular_read(ZxRuntime *r, ZxValue self, const ZxValue *args,
                            size_t count) {
  (void)self;
  size_t offset = io_limit(r, args, count, 1, "regularFile.read", 9007199254740991.0);
  size_t maximum = io_limit(r, args, count, 2, "regularFile.read", 65536);
  RegularFile *file = regular_checked(r, args, count);
  uint64_t size = (uint64_t)file->original.st_size;
  size_t length = offset >= size            ? 0
                  : size - offset < maximum ? size - offset
                                            : maximum;
  unsigned char bytes[65536];
  size_t used = 0;
  int error = 0;
  while (used < length) {
    ssize_t got = pread(file->fd, bytes + used, length - used, (off_t)(offset + used));
    if (got < 0 && errno == EINTR) {
      continue;
    }
    if (got <= 0) {
      error = got < 0 ? errno : EIO;
      break;
    }
    used += (size_t)got;
  }
  struct stat after;
  if (!error && (fstat(file->fd, &after) || !same_file(&file->original, &after))) {
    error = EIO;
  }
  ZxValue result = error ? zx_void() : zx_numeric_array(r, ZX_TA_U8, bytes, used);
  wipe_bytes(bytes, sizeof bytes);
  if (error) {
    regular_release(file);
    io_errno(r, "regularFile.read", error);
  }
  return result;
}

static ZxValue open_regular_file(ZxRuntime *r, ZxValue self, const ZxValue *args,
                                 size_t count) {
  (void)self;
  int follow = io_follow(r, args, count, 1, "openRegularFile");
  char *path = io_string(r, args, count, 0, "openRegularFile");
  int fd = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOCTTY |
                          (follow ? 0 : O_NOFOLLOW));
  int error = fd < 0 ? errno : 0;
  free(path);
  struct stat info;
  if (!error && fstat(fd, &info)) {
    error = errno;
  }
  if (!error && (!S_ISREG(info.st_mode) || info.st_size < 0 ||
                 (uint64_t)info.st_size > UINT64_C(9007199254740991))) {
    error = EINVAL;
  }
  RegularFile *file = error ? NULL : malloc(sizeof *file);
  if (!error && !file) {
    error = ENOMEM;
  }
  if (error) {
    if (fd >= 0) {
      close(fd);
    }
    io_errno(r, "openRegularFile", error);
  }
  file->fd = fd;
  file->original = info;
  ZxValue methods = zx_object(r, NULL, NULL, 0);
  io_bind(r, methods, "snapshot", regular_snapshot);
  io_bind(r, methods, "read", regular_read);
  io_bind(r, methods, "close", regular_close);
  return zx_userdata(r, &regular_class, file, methods);
}

static ZxValue executable(ZxRuntime *r, ZxValue self, const ZxValue *args,
                          size_t count) {
  (void)self;
  char *path = io_string(r, args, count, 0, "executable");
  struct stat info;
  int ok = !stat(path, &info) && S_ISREG(info.st_mode) && !access(path, X_OK);
  free(path);
  return zx_boolean(ok);
}

static int directory_flags(void) {
#ifdef O_PATH
  return O_PATH | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW;
#else
  return O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW;
#endif
}

static int private_mode(int fd) {
#ifdef O_PATH
  /* O_PATH lets the owner repair a mode000 directory without following its
     original pathname again. /proc refers to the already-selected inode. */
  char path[64];
  snprintf(path, sizeof path, "/proc/self/fd/%d", fd);
  return chmod(path, 0700);
#else
  return fchmod(fd, 0700);
#endif
}

static ZxValue private_directory(ZxRuntime *r, ZxValue self, const ZxValue *args,
                                 size_t count) {
  (void)self;
  char *path = io_string(r, args, count, 0, "privateDirectory");
  int directory = open(path[0] == '/' ? "/" : ".", directory_flags());
  int error = directory < 0 ? errno : 0;
  char *cursor = path + (path[0] == '/');
  if (!*cursor) {
    error = EINVAL;
  }
  while (!error && *cursor) {
    char *end = strchr(cursor, '/');
    if (end) {
      *end = 0;
    }
    if (!*cursor || !strcmp(cursor, ".") || !strcmp(cursor, "..")) {
      error = EINVAL;
      break;
    }
    int made = mkdirat(directory, cursor, 0700) == 0;
    if (!made && errno != EEXIST) {
      error = errno;
      break;
    }
    int next = openat(directory, cursor, directory_flags());
    if (next < 0) {
      error = errno;
      break;
    }
    if (made && private_mode(next)) {
      error = errno;
      close(next);
      break;
    }
    close(directory);
    directory = next;
    cursor = end ? end + 1 : cursor + strlen(cursor);
  }
  struct stat info;
  if (!error && (fstat(directory, &info) || info.st_uid != geteuid())) {
    error = EPERM;
  }
  if (!error && private_mode(directory)) {
    error = errno;
  }
  if (directory >= 0) {
    close(directory);
  }
  free(path);
  if (error) {
    io_errno(r, "privateDirectory", error);
  }
  return zx_void();
}

static int open_parent(char *path, char **leaf) {
  char *separator = strrchr(path, '/');
  if (!separator) {
    *leaf = path;
    return open(".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  }
  *separator = 0;
  *leaf = separator + 1;
  if (!**leaf || !strcmp(*leaf, ".") || !strcmp(*leaf, "..")) {
    errno = EINVAL;
    return -1;
  }
  return open(separator == path ? "/" : path,
              O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
}

static int stage_file(int directory, char name[48]) {
  unsigned char random[16];
  int source = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
  if (source < 0) {
    return -1;
  }
  size_t used = 0;
  while (used < sizeof random) {
    ssize_t got = read(source, random + used, sizeof random - used);
    if (got < 0 && errno == EINTR) {
      continue;
    }
    if (got <= 0) {
      int error = got < 0 ? errno : EIO;
      close(source);
      errno = error;
      return -1;
    }
    used += (size_t)got;
  }
  close(source);
  strcpy(name, ".zx-write-");
  for (size_t i = 0; i < sizeof random; i++) {
    snprintf(name + 10 + i * 2, 3, "%02x", random[i]);
  }
  return openat(directory, name, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW,
                0600);
}

static ZxValue atomic_write(ZxRuntime *r, ZxValue self, const ZxValue *args,
                            size_t count) {
  (void)self;
  size_t limit = count > 2 && args[2].type != ZX_VOID
                     ? io_limit(r, args, count, 2, "atomicWrite", PROCESS_IO_LIMIT)
                     : PROCESS_IO_LIMIT;
  int kind = 0;
  size_t size = 0;
  const unsigned char *bytes =
      count > 1 ? zx_numeric_elements(args[1], &kind, &size) : NULL;
  if (!bytes || kind != ZX_TA_U8 || size > limit) {
    io_fail(r, "atomicWrite", "expected bounded Uint8Array");
  }
  char *path = io_string(r, args, count, 0, "atomicWrite"), *leaf;
  int directory = open_parent(path, &leaf), error = directory < 0 ? errno : 0;
  char stage[48] = {0};
  int fd = error ? -1 : stage_file(directory, stage);
  if (!error && fd < 0) {
    error = errno;
  }
  int created = fd >= 0, published = 0;
  if (!error && (fchmod(fd, 0600) || write_all(fd, bytes, size) || sync_fd(fd))) {
    error = errno;
  }
  if (fd >= 0 && close(fd) && !error) {
    error = errno;
  }
  if (!error) {
    if (renameat(directory, stage, directory, leaf)) {
      error = errno;
    } else {
      published = 1;
    }
  }
  if (!error && sync_fd(directory)) {
    error = errno;
  }
  if (created && !published) {
    unlinkat(directory, stage, 0);
  }
  if (directory >= 0) {
    close(directory);
  }
  free(path);
  if (error) {
    io_errno(r, "atomicWrite", error);
  }
  return zx_void();
}

static ZxValue temporary_directory(ZxRuntime *r, ZxValue self, const ZxValue *args,
                                   size_t count) {
  (void)self;
  /* Validate prefix before allocating either path. */
  if (count < 2 || args[0].type != ZX_STRING || args[1].type != ZX_STRING) {
    io_fail(r, "temporaryDirectory", "expected parent and basename prefix");
  }
  size_t length;
  char *prefix = zx_to_utf8_bytes(r, args[1], &length);
  if (!length || length > 128 || memchr(prefix, 0, length) || strchr(prefix, '/')) {
    free(prefix);
    io_fail(r, "temporaryDirectory", "invalid basename prefix");
  }
  size_t parent_size;
  char *parent = zx_to_utf8_bytes(r, args[0], &parent_size);
  if (!parent_size || parent_size > 4096 || memchr(parent, 0, parent_size)) {
    free(parent);
    free(prefix);
    io_fail(r, "temporaryDirectory", "invalid parent");
  }
  char path[4352];
  snprintf(path, sizeof path, "%s/%sXXXXXX", parent, prefix);
  free(parent);
  free(prefix);
  if (!mkdtemp(path)) {
    io_errno(r, "temporaryDirectory", errno);
  }
  if (chmod(path, 0700)) {
    int error = errno;
    rmdir(path);
    io_errno(r, "temporaryDirectory", error);
  }
  return zx_utf8(r, path);
}

static ZxValue rename_no_replace(ZxRuntime *r, ZxValue self, const ZxValue *args,
                                 size_t count) {
  (void)self;
  if (count < 2 || args[0].type != ZX_STRING || args[1].type != ZX_STRING) {
    io_fail(r, "renameNoReplace", "expected source and destination");
  }
  size_t a, b;
  char *source = zx_to_utf8_bytes(r, args[0], &a),
       *target = zx_to_utf8_bytes(r, args[1], &b);
  int error =
      !a || !b || a > 4096 || b > 4096 || memchr(source, 0, a) || memchr(target, 0, b)
          ? EINVAL
          : 0;
  if (!error) {
#if defined(SYS_renameat2) && !defined(__EMSCRIPTEN__)
    if (syscall(SYS_renameat2, AT_FDCWD, source, AT_FDCWD, target, 1)) {
      error = errno;
    }
#else
    error = ENOSYS;
#endif
  }
  free(source);
  free(target);
  if (error) {
    io_errno(r, "renameNoReplace", error);
  }
  return zx_void();
}

static ZxValue copy_exclusive(ZxRuntime *r, ZxValue self, const ZxValue *args,
                              size_t count) {
  (void)self;
  size_t expected = io_limit(r, args, count, 2, "copyExclusive", 9007199254740991.0);
  if (count < 2 || args[0].type != ZX_STRING || args[1].type != ZX_STRING) {
    io_fail(r, "copyExclusive", "expected source and destination");
  }
  size_t a, b;
  char *source = zx_to_utf8_bytes(r, args[0], &a),
       *target = zx_to_utf8_bytes(r, args[1], &b);
  int error =
      !a || !b || a > 4096 || b > 4096 || memchr(source, 0, a) || memchr(target, 0, b)
          ? EINVAL
          : 0;
  int input = error ? -1 : open(source, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
  if (!error && input < 0) {
    error = errno;
  }
  struct stat before, after;
  if (!error && (fstat(input, &before) || !S_ISREG(before.st_mode) ||
                 before.st_size < 0 || (uint64_t)before.st_size != expected)) {
    error = EINVAL;
  }
  int output =
      error ? -1
            : open(target, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
  if (!error && output < 0) {
    error = errno;
  }
  unsigned char bytes[65536];
  size_t used = 0;
  while (!error) {
    ssize_t got = read(input, bytes, sizeof bytes);
    if (got < 0 && errno == EINTR) {
      continue;
    }
    if (got < 0) {
      error = errno;
      break;
    }
    if (!got) {
      break;
    }
    if ((size_t)got > expected - used) {
      error = EIO;
      break;
    }
    if (write_all(output, bytes, (size_t)got)) {
      error = errno;
      break;
    }
    used += (size_t)got;
  }
  wipe_bytes(bytes, sizeof bytes);
  if (!error &&
      (used != expected || fstat(input, &after) || !same_file(&before, &after))) {
    error = EIO;
  }
  if (!error && (fchmod(output, 0600) || sync_fd(output))) {
    error = errno;
  }
  if (input >= 0) {
    close(input);
  }
  if (output >= 0 && close(output) && !error) {
    error = errno;
  }
  if (output >= 0 && error) {
    unlink(target);
  }
  free(source);
  free(target);
  if (error) {
    io_errno(r, "copyExclusive", error);
  }
  return zx_void();
}

#ifndef __EMSCRIPTEN__
typedef struct {
  pthread_mutex_t mutex, reference_mutex;
  size_t references;
} ProcessMutex;

typedef struct {
  int fd;
  ProcessMutex *mutex;
} ProcessLease;

static void mutex_release(ProcessMutex *mutex) {
  pthread_mutex_lock(&mutex->reference_mutex);
  int last = !--mutex->references;
  pthread_mutex_unlock(&mutex->reference_mutex);
  if (last) {
    pthread_mutex_destroy(&mutex->mutex);
    pthread_mutex_destroy(&mutex->reference_mutex);
    free(mutex);
  }
}

static void lease_release(ProcessLease *lease) {
  if (lease->fd >= 0) {
    flock(lease->fd, LOCK_UN);
    close(lease->fd);
    lease->fd = -1;
  }
  if (lease->mutex) {
    pthread_mutex_unlock(&lease->mutex->mutex);
    mutex_release(lease->mutex);
    lease->mutex = NULL;
  }
}

static void lease_finalize(void *data) {
  ProcessLease *lease = data;
  lease_release(lease);
  free(lease);
}

static const ZxClass lease_class = {.name = "ProcessLease", .finalize = lease_finalize};

static ZxValue lease_close(ZxRuntime *r, ZxValue self, const ZxValue *args,
                           size_t count) {
  (void)r;
  (void)self;
  ProcessLease *lease = zx_check_userdata(args, count, 0, &lease_class, "lease.close");
  lease_release(lease);
  return zx_void();
}

static ZxValue lease_object(ZxRuntime *r, ProcessLease *lease) {
  ZxValue methods = zx_object(r, NULL, NULL, 0);
  io_bind(r, methods, "close", lease_close);
  return zx_userdata(r, &lease_class, lease, methods);
}

static ZxValue try_file_lock(ZxRuntime *r, ZxValue self, const ZxValue *args,
                             size_t count) {
  (void)self;
  char *path = io_string(r, args, count, 0, "tryFileLock");
  int fd = open(path, O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK, 0600),
      error = errno;
  free(path);
  if (fd < 0) {
    io_errno(r, "tryFileLock", error);
  }
  struct stat info;
  if (fstat(fd, &info) || !S_ISREG(info.st_mode)) {
    close(fd);
    io_fail(r, "tryFileLock", "lock must be a regular file");
  }
  if (flock(fd, LOCK_EX | LOCK_NB)) {
    error = errno;
    close(fd);
    if (error == EWOULDBLOCK || error == EAGAIN) {
      return zx_null();
    }
    io_errno(r, "tryFileLock", error);
  }
  ProcessLease *lease = calloc(1, sizeof *lease);
  if (!lease) {
    close(fd);
    io_errno(r, "tryFileLock", ENOMEM);
  }
  lease->fd = fd;
  return lease_object(r, lease);
}

static void mutex_finalize(void *data) {
  mutex_release(data);
}

static const ZxClass mutex_class = {.name = "ProcessMutex", .finalize = mutex_finalize};

static ZxValue mutex_acquire(ZxRuntime *r, ZxValue self, const ZxValue *args,
                             size_t count) {
  (void)self;
  ProcessMutex *mutex =
      zx_check_userdata(args, count, 0, &mutex_class, "mutex.acquire");
  ProcessLease *lease = calloc(1, sizeof *lease);
  if (!lease) {
    io_errno(r, "mutex.acquire", ENOMEM);
  }
  int error = pthread_mutex_lock(&mutex->mutex);
  if (error) {
    free(lease);
    io_errno(r, "mutex.acquire", error);
  }
  pthread_mutex_lock(&mutex->reference_mutex);
  mutex->references++;
  pthread_mutex_unlock(&mutex->reference_mutex);
  lease->mutex = mutex;
  lease->fd = -1;
  return lease_object(r, lease);
}

static ZxValue create_mutex(ZxRuntime *r, ZxValue self, const ZxValue *args,
                            size_t count) {
  (void)self;
  (void)args;
  (void)count;
  ProcessMutex *mutex = calloc(1, sizeof *mutex);
  if (!mutex) {
    io_errno(r, "createMutex", ENOMEM);
  }
  pthread_mutexattr_t attributes;
  int error = pthread_mutexattr_init(&attributes);
  if (!error) {
    error = pthread_mutexattr_settype(&attributes, PTHREAD_MUTEX_ERRORCHECK);
    if (!error) {
      error = pthread_mutex_init(&mutex->mutex, &attributes);
    }
    pthread_mutexattr_destroy(&attributes);
  }
  if (error) {
    free(mutex);
    io_errno(r, "createMutex", error);
  }
  error = pthread_mutex_init(&mutex->reference_mutex, NULL);
  if (error) {
    pthread_mutex_destroy(&mutex->mutex);
    free(mutex);
    io_errno(r, "createMutex", error);
  }
  mutex->references = 1;
  ZxValue methods = zx_object(r, NULL, NULL, 0);
  io_bind(r, methods, "acquire", mutex_acquire);
  return zx_userdata(r, &mutex_class, mutex, methods);
}
#else
static ZxValue try_file_lock(ZxRuntime *r, ZxValue self, const ZxValue *args,
                             size_t count) {
  (void)self;
  (void)args;
  (void)count;
  io_fail(r, "tryFileLock", "host locks unavailable");
}

static ZxValue create_mutex(ZxRuntime *r, ZxValue self, const ZxValue *args,
                            size_t count) {
  (void)self;
  (void)args;
  (void)count;
  io_fail(r, "createMutex", "host mutex unavailable");
}
#endif
void zx_process_files_register(ZxRuntime *r) {
  zx_register_native(r, "process.readRegular", read_regular);
  zx_register_native(r, "process.openRegularFile", open_regular_file);
  zx_register_native(r, "process.readDescriptor", read_descriptor);
  zx_register_native(r, "process.readInto", read_into);
  zx_register_native(r, "process.snapshot", snapshot);
  zx_register_native(r, "process.executable", executable);
  zx_register_native(r, "process.privateDirectory", private_directory);
  zx_register_native(r, "process.atomicWrite", atomic_write);
  zx_register_native(r, "process.temporaryDirectory", temporary_directory);
  zx_register_native(r, "process.renameNoReplace", rename_no_replace);
  zx_register_native(r, "process.copyExclusive", copy_exclusive);
  zx_register_native(r, "process.tryFileLock", try_file_lock);
  zx_register_native(r, "process.createMutex", create_mutex);
}
