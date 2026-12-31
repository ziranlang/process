#ifndef ZIRAN_PROCESS_DIRECTORY_HOST_H
#define ZIRAN_PROCESS_DIRECTORY_HOST_H

/* A directory cookie is opaque and may be wider than the mantissa of a ZX
 * number. Keep it in two 32-bit words, including on round trips to SEEK_SET. */
#if defined(__linux__) && !defined(__ANDROID__)
#include <sys/syscall.h>
#endif

static ZxValue file_directory(ZxRuntime *r, ZxValue request, const char *call, int fd) {
#if defined(__linux__) && !defined(__ANDROID__) && defined(SYS_getdents64) &&          \
    __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
  if (!strcmp(call, "getdents64")) {
    double length = file_number(r, request, "length", -1);
    if (!(length >= 0 && length <= 16384 && length == floor(length))) {
      return file_error(r, EINVAL, call, NULL, NULL);
    }
    /* The kernel leaves alignment padding untouched. Never return host data
     * from a previous allocation in those bytes. */
    unsigned char *buf = calloc((size_t)length + 1, 1);
    if (!buf) {
      return file_error(r, ENOMEM, call, NULL, NULL);
    }
    long n = syscall(SYS_getdents64, fd, buf, (size_t)length);
    ZxValue result =
        n < 0 ? file_error(r, errno, call, NULL, NULL)
              : file_reply(r, "value", zx_numeric_array(r, ZX_TA_U8, buf, (size_t)n));
    free(buf);
    return result;
  }
  double lo = file_number(r, request, "lo", -1), hi = file_number(r, request, "hi", -1);
  double whence = file_number(r, request, "whence", -1);
  if (!(lo >= 0 && lo <= UINT32_MAX && lo == floor(lo) && hi >= 0 && hi <= UINT32_MAX &&
        hi == floor(hi) && whence >= 0 && whence <= 2 && whence == floor(whence))) {
    return file_error(r, EINVAL, call, NULL, NULL);
  }
  struct stat info;
  if (fstat(fd, &info)) {
    return file_error(r, errno, call, NULL, NULL);
  }
  if (!S_ISDIR(info.st_mode)) {
    return file_error(r, ENOTDIR, call, NULL, NULL);
  }
  int64_t offset = (int64_t)(((uint64_t)hi << 32) | (uint32_t)lo);
  if ((int64_t)(off_t)offset != offset) {
    return file_error(r, EOVERFLOW, call, NULL, NULL);
  }
  off_t pos = lseek(fd, (off_t)offset, (int)whence);
  if (pos == (off_t)-1) {
    return file_error(r, errno, call, NULL, NULL);
  }
  ZxValue words[] = {zx_number((uint32_t)pos), zx_number((uint64_t)pos >> 32)};
  return file_reply(r, "value", zx_array(r, words, 2));
#else
  (void)request;
  (void)fd;
  return file_error(r, ENOSYS, call, NULL, NULL);
#endif
}
#endif
