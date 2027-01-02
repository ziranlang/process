#ifndef ZIRAN_PROCESS_PCM_HOST_H
#define ZIRAN_PROCESS_PCM_HOST_H
#if defined(__linux__) && !defined(__ANDROID__)
#include <sound/asound.h>
#include <sys/ioctl.h>
#include <sys/sysmacros.h>

/* The service accepts only fixed, pointer-free PCM records or bounded
 * interleaved sample bytes. The operation selects a native request here.
 * The caller cannot choose a native ioctl number or a buffer pointer. */
static ZxValue file_pcm(ZxRuntime *r, ZxValue request, int fd) {
  const char *op = "pcm";
  double command = file_number(r, request, "command", 0);
  if (!(command >= 1 && command <= 8 && floor(command) == command)) {
    return file_error(r, EINVAL, op, NULL, NULL);
  }
  struct stat info;
  if (fstat(fd, &info)) {
    return file_error(r, errno, op, NULL, NULL);
  }
  if (!S_ISCHR(info.st_mode) || major(info.st_rdev) != 116) {
    return file_error(r, ENOTTY, op, NULL, NULL);
  }
  struct snd_pcm_info pcm = {0};
  if (ioctl(fd, SNDRV_PCM_IOCTL_INFO, &pcm) < 0 ||
      pcm.stream != SNDRV_PCM_STREAM_PLAYBACK) {
    return file_error(r, ENOTTY, op, NULL, NULL);
  }
  ZxValue data = zx_get(r, request, file_key(r, "data"));
  if (data.type != ZX_STRING || !zx_byte_view(r, data)) {
    return file_error(r, EINVAL, op, NULL, NULL);
  }
  size_t n = data.heap->length;
  const void *src = zx_byte_view(r, data);
  if (command == 8) {
    /* write bounds the kernel read by bytes even if the device's current
     * frame width differs from the last negotiated value. */
    if (n > 1048576) {
      return file_error(r, EMSGSIZE, op, NULL, NULL);
    }
    ssize_t result = write(fd, src, n);
    return result < 0 ? file_error(r, errno, op, NULL, NULL)
                      : file_reply(r, "value", zx_number(result));
  }
  static const unsigned long commands[] = {0,
                                           SNDRV_PCM_IOCTL_PVERSION,
                                           SNDRV_PCM_IOCTL_HW_REFINE,
                                           SNDRV_PCM_IOCTL_HW_PARAMS,
                                           SNDRV_PCM_IOCTL_SW_PARAMS,
                                           SNDRV_PCM_IOCTL_PREPARE,
                                           SNDRV_PCM_IOCTL_DROP,
                                           SNDRV_PCM_IOCTL_DRAIN};
  unsigned long code = commands[(unsigned)command];

  union {
    int version;
    struct snd_pcm_hw_params hw;
    struct snd_pcm_sw_params sw;
  } record = {0};

  size_t size = _IOC_SIZE(code);
  if (n != ((_IOC_DIR(code) & _IOC_WRITE) ? size : 0) || size > sizeof record) {
    return file_error(r, EINVAL, op, NULL, NULL);
  }
  if (n) {
    memcpy(&record, src, n);
  }
  if (ioctl(fd, code, &record) < 0) {
    return file_error(r, errno, op, NULL, NULL);
  }
  return file_reply(r, "value", zx_byte_string(r, (const char *)&record, size));
}
#endif
#endif
