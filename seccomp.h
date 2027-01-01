#ifndef ZIRAN_PROCESS_SECCOMP_H
#define ZIRAN_PROCESS_SECCOMP_H
#include <stddef.h>
#include <stdint.h>

/* Builds the program of a Linux system call filter from a list of rules. This is
 * portable C that only writes numbers: it can prepare the filter of another
 * architecture. To apply one, pass the steps to seccomp(2) as `struct sock_filter`,
 * which has the same layout, or to the `sandbox:filter` request of this module.
 *
 * The kernel gives the filter the number of the call and its six arguments as 64-bit
 * numbers. A filter cannot follow pointers. */

/* Architectures, as linux/audit.h numbers them. Calls for another one, such as 32-bit
 * calls on x86-64, kill the process. */
#define ZIRAN_SECCOMP_X86_64 UINT32_C(0xc000003e)
#define ZIRAN_SECCOMP_AARCH64 UINT32_C(0xc00000b7)
#define ZIRAN_SECCOMP_RISCV64 UINT32_C(0xc00000f3)

/* What happens to a call. */
#define ZIRAN_SECCOMP_KILL UINT32_C(0x80000000)
#define ZIRAN_SECCOMP_ALLOW UINT32_C(0x7fff0000)
#define ZIRAN_SECCOMP_ERROR(number) (UINT32_C(0x00050000) | ((number) & 0xffffu))

enum {
  ZIRAN_SECCOMP_EQUAL,
  ZIRAN_SECCOMP_DIFFERENT,
  ZIRAN_SECCOMP_BELOW,
  ZIRAN_SECCOMP_AT_MOST,
  ZIRAN_SECCOMP_ABOVE,
  ZIRAN_SECCOMP_AT_LEAST,
  ZIRAN_SECCOMP_BITS /* The bits of `mask` are as in `value`. */
};

typedef struct {
  uint8_t argument; /* 0 to 5. */
  uint8_t compare;
  uint8_t wide; /* All 64 bits. Otherwise the lower 32, as for an int. */
  uint64_t value, mask;
} ZiranSeccompTest;

/* Applies to a call when all its tests hold. */
typedef struct {
  uint32_t call;
  const ZiranSeccompTest *tests;
  size_t count;
} ZiranSeccompRule;

typedef struct {
  uint32_t architecture;
  uint32_t matched, otherwise;
  /* On x86-64, also treat the calls of the x32 interface as matched. They have their
   * own numbers, which rules for the usual numbers do not cover. */
  int refuse_x32;
  const ZiranSeccompRule *rules; /* Those of the same call stand together. */
  size_t count;
} ZiranSeccompFilter;

typedef struct {
  uint16_t code;
  uint8_t yes, no;
  uint32_t value;
} ZiranSeccompStep;

enum { ZIRAN_SECCOMP_MAXIMUM = 4096, ZIRAN_SECCOMP_TESTS = 32 };

typedef struct {
  ZiranSeccompStep *steps;
  size_t count, room;
  int error;
} ZiranSeccompWriter;

static inline size_t ziran_seccomp_step(ZiranSeccompWriter *w, unsigned code,
                                        unsigned yes, unsigned no, uint32_t value) {
  if (w->count == w->room || yes > 255 || no > 255) {
    w->error = 1;
    return 0;
  }
  w->steps[w->count] =
      (ZiranSeccompStep){(uint16_t)code, (uint8_t)yes, (uint8_t)no, value};
  return w->count++;
}

/* Codes of classic BPF, from linux/bpf_common.h. */
enum {
  ZIRAN_SECCOMP_LOAD = 0x20,
  ZIRAN_SECCOMP_AND = 0x54,
  ZIRAN_SECCOMP_GO = 0x05,
  ZIRAN_SECCOMP_IF_EQUAL = 0x15,
  ZIRAN_SECCOMP_IF_ABOVE = 0x25,
  ZIRAN_SECCOMP_IF_AT_LEAST = 0x35,
  ZIRAN_SECCOMP_RETURN = 0x06
};

/* Marks jumps to the end of the rule until its place is known. */
enum { ZIRAN_SECCOMP_FAIL = 255 };

static inline void ziran_seccomp_test(ZiranSeccompWriter *w,
                                      const ZiranSeccompTest *t) {
  enum { FAIL = ZIRAN_SECCOMP_FAIL };

  uint32_t low = (uint32_t)t->value, high = (uint32_t)(t->value >> 32);
  uint32_t place = 16 + 8 * (uint32_t)t->argument;
  unsigned compare = t->compare, bits = compare == ZIRAN_SECCOMP_BITS;
  if (t->argument > 5 || compare > ZIRAN_SECCOMP_BITS) {
    w->error = 1;
    return;
  }
  if (bits) {
    low &= (uint32_t)t->mask;
    high &= (uint32_t)(t->mask >> 32);
  }
  /* The upper half decides unless it is equal. All supported systems are little-endian.
   */
  if (t->wide) {
    unsigned half = 2 + bits; /* The steps of the lower half. */
    ziran_seccomp_step(w, ZIRAN_SECCOMP_LOAD, 0, 0, place + 4);
    if (bits) {
      ziran_seccomp_step(w, ZIRAN_SECCOMP_AND, 0, 0, (uint32_t)(t->mask >> 32));
    }
    if (compare == ZIRAN_SECCOMP_ABOVE || compare == ZIRAN_SECCOMP_AT_LEAST) {
      ziran_seccomp_step(w, ZIRAN_SECCOMP_IF_ABOVE, half + 1, 0, high);
      ziran_seccomp_step(w, ZIRAN_SECCOMP_IF_EQUAL, 0, FAIL, high);
    } else if (compare == ZIRAN_SECCOMP_BELOW || compare == ZIRAN_SECCOMP_AT_MOST) {
      ziran_seccomp_step(w, ZIRAN_SECCOMP_IF_ABOVE, FAIL, 0, high);
      ziran_seccomp_step(w, ZIRAN_SECCOMP_IF_EQUAL, 0, half, high);
    } else {
      ziran_seccomp_step(w, ZIRAN_SECCOMP_IF_EQUAL, 0,
                         compare == ZIRAN_SECCOMP_DIFFERENT ? half : FAIL, high);
    }
  }
  ziran_seccomp_step(w, ZIRAN_SECCOMP_LOAD, 0, 0, place);
  if (bits) {
    ziran_seccomp_step(w, ZIRAN_SECCOMP_AND, 0, 0, (uint32_t)t->mask);
  }
  unsigned code = compare == ZIRAN_SECCOMP_BELOW || compare == ZIRAN_SECCOMP_AT_LEAST
                      ? ZIRAN_SECCOMP_IF_AT_LEAST
                  : compare == ZIRAN_SECCOMP_AT_MOST || compare == ZIRAN_SECCOMP_ABOVE
                      ? ZIRAN_SECCOMP_IF_ABOVE
                      : ZIRAN_SECCOMP_IF_EQUAL;
  int opposite = compare == ZIRAN_SECCOMP_BELOW || compare == ZIRAN_SECCOMP_AT_MOST ||
                 compare == ZIRAN_SECCOMP_DIFFERENT;
  ziran_seccomp_step(w, code, opposite ? FAIL : 0, opposite ? 0 : FAIL, low);
}

static inline void ziran_seccomp_rule(ZiranSeccompWriter *w,
                                      const ZiranSeccompRule *rule, uint32_t matched) {
  size_t start = w->count;
  if (rule->count > ZIRAN_SECCOMP_TESTS) {
    w->error = 1;
    return;
  }
  for (size_t i = 0; i < rule->count; i++) {
    ziran_seccomp_test(w, &rule->tests[i]);
  }
  ziran_seccomp_step(w, ZIRAN_SECCOMP_RETURN, 0, 0, matched);
  /* A rule has at most 193 steps, so these distances are never the mark itself. */
  for (size_t i = start; i < w->count && !w->error; i++) {
    uint8_t far = (uint8_t)(w->count - i - 1);
    if ((w->steps[i].code & 7) == ZIRAN_SECCOMP_GO) {
      w->steps[i].yes = w->steps[i].yes == ZIRAN_SECCOMP_FAIL ? far : w->steps[i].yes;
      w->steps[i].no = w->steps[i].no == ZIRAN_SECCOMP_FAIL ? far : w->steps[i].no;
    }
  }
}

/* Writes the program. Returns its number of steps, or 0 when it has more than `room` or
 * the kernel's maximum, or when a rule is not valid. */
static inline size_t ziran_seccomp_build(const ZiranSeccompFilter *filter,
                                         ZiranSeccompStep *steps, size_t room) {
  ZiranSeccompWriter w = {steps, 0, room, 0};
  if (room > ZIRAN_SECCOMP_MAXIMUM) {
    w.room = ZIRAN_SECCOMP_MAXIMUM;
  }
  ziran_seccomp_step(&w, ZIRAN_SECCOMP_LOAD, 0, 0, 4);
  ziran_seccomp_step(&w, ZIRAN_SECCOMP_IF_EQUAL, 1, 0, filter->architecture);
  ziran_seccomp_step(&w, ZIRAN_SECCOMP_RETURN, 0, 0, ZIRAN_SECCOMP_KILL);
  ziran_seccomp_step(&w, ZIRAN_SECCOMP_LOAD, 0, 0, 0);
  if (filter->refuse_x32 && filter->architecture == ZIRAN_SECCOMP_X86_64) {
    ziran_seccomp_step(&w, ZIRAN_SECCOMP_IF_AT_LEAST, 0, 1, UINT32_C(0x40000000));
    ziran_seccomp_step(&w, ZIRAN_SECCOMP_RETURN, 0, 0, filter->matched);
  }
  for (size_t i = 0; i < filter->count && !w.error;) {
    uint32_t call = filter->rules[i].call;
    ziran_seccomp_step(&w, ZIRAN_SECCOMP_IF_EQUAL, 1, 0, call);
    size_t skip = ziran_seccomp_step(&w, ZIRAN_SECCOMP_GO, 0, 0, 0);
    int always = 0;
    for (; i < filter->count && filter->rules[i].call == call; i++) {
      if (!always) {
        ziran_seccomp_rule(&w, &filter->rules[i], filter->matched);
      }
      always |= !filter->rules[i].count;
    }
    if (!always) {
      ziran_seccomp_step(&w, ZIRAN_SECCOMP_RETURN, 0, 0, filter->otherwise);
    }
    if (!w.error) {
      steps[skip].value = (uint32_t)(w.count - skip - 1);
    }
  }
  ziran_seccomp_step(&w, ZIRAN_SECCOMP_RETURN, 0, 0, filter->otherwise);
  return w.error ? 0 : w.count;
}
#endif
