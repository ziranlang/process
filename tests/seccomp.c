/* cc -std=c99 -Wall -Wextra -Werror -fsanitize=address,undefined -I.. seccomp.c &&
 * ./a.out
 *
 * Runs the built programs and compares every decision with the rules themselves. */
#include <assert.h>
#include <seccomp.h>
#include <stdio.h>
#include <string.h>

typedef struct {
  uint32_t call, architecture;
  uint64_t pointer, arguments[6];
} Data;

/* As the kernel does, including its demand that jumps only go forward and stay inside.
 */
static uint32_t run(const ZiranSeccompStep *steps, size_t count, const Data *data) {
  uint32_t value = 0;
  for (size_t at = 0;; at++) {
    assert(at < count);
    const ZiranSeccompStep *s = &steps[at];
    int yes;
    switch (s->code) {
    case ZIRAN_SECCOMP_LOAD:
      assert(s->value % 4 == 0 && s->value < sizeof *data);
      memcpy(&value, (const char *)data + s->value, 4);
      continue;
    case ZIRAN_SECCOMP_AND:
      value &= s->value;
      continue;
    case ZIRAN_SECCOMP_GO:
      at += s->value;
      continue;
    case ZIRAN_SECCOMP_RETURN:
      return s->value;
    case ZIRAN_SECCOMP_IF_EQUAL:
      yes = value == s->value;
      break;
    case ZIRAN_SECCOMP_IF_ABOVE:
      yes = value > s->value;
      break;
    default:
      assert(s->code == ZIRAN_SECCOMP_IF_AT_LEAST);
      yes = value >= s->value;
    }
    at += yes ? s->yes : s->no;
  }
}

static int holds(const ZiranSeccompTest *t, const Data *data) {
  uint64_t mask = t->wide ? UINT64_MAX : UINT32_MAX;
  uint64_t given = data->arguments[t->argument] & mask, value = t->value & mask;
  switch (t->compare) {
  case ZIRAN_SECCOMP_EQUAL:
    return given == value;
  case ZIRAN_SECCOMP_DIFFERENT:
    return given != value;
  case ZIRAN_SECCOMP_BELOW:
    return given < value;
  case ZIRAN_SECCOMP_AT_MOST:
    return given <= value;
  case ZIRAN_SECCOMP_ABOVE:
    return given > value;
  case ZIRAN_SECCOMP_AT_LEAST:
    return given >= value;
  default:
    return (given & t->mask) == (value & t->mask);
  }
}

static uint32_t expected(const ZiranSeccompFilter *f, const Data *data) {
  if (data->architecture != f->architecture) {
    return ZIRAN_SECCOMP_KILL;
  }
  if (f->refuse_x32 && data->call >= 0x40000000) {
    return f->matched;
  }
  for (size_t i = 0; i < f->count; i++) {
    size_t k = 0;
    while (k < f->rules[i].count && holds(&f->rules[i].tests[k], data)) {
      k++;
    }
    if (f->rules[i].call == data->call && k == f->rules[i].count) {
      return f->matched;
    }
  }
  return f->otherwise;
}

static uint64_t seed = 1;

static uint64_t pick(void) {
  seed ^= seed << 13;
  seed ^= seed >> 7;
  return seed ^= seed << 17;
}

static uint64_t number(void) {
  static const uint64_t edges[] = {
      0,          1,          2,           3,
      UINT32_MAX, UINT64_MAX, 1ull << 32,  (1ull << 32) + 1,
      2ull << 32, 1ull << 31, 0xfffffffeu, 1ull << 63};
  return edges[pick() % 12];
}

int main(void) {
  static ZiranSeccompStep steps[ZIRAN_SECCOMP_MAXIMUM];
  static ZiranSeccompTest tests[40][ZIRAN_SECCOMP_TESTS];
  static ZiranSeccompRule rules[40];
  long decisions = 0;
  for (int round = 0; round < 20000; round++) {
    ZiranSeccompFilter f = {ZIRAN_SECCOMP_X86_64,
                            ZIRAN_SECCOMP_ERROR(1),
                            ZIRAN_SECCOMP_ALLOW,
                            (int)(pick() % 2),
                            rules,
                            pick() % (round % 50 ? 5 : 40)};
    for (size_t i = 0, call = 0; i < f.count; i++) {
      call += pick() % 2;
      rules[i] =
          (ZiranSeccompRule){(uint32_t)call, tests[i],
                             pick() % (round % 50 ? 4 : ZIRAN_SECCOMP_TESTS + 1)};
      for (size_t k = 0; k < rules[i].count; k++) {
        tests[i][k] = (ZiranSeccompTest){(uint8_t)(pick() % 6), (uint8_t)(pick() % 7),
                                         (uint8_t)(pick() % 2), number(), number()};
      }
    }
    size_t count = ziran_seccomp_build(&f, steps, ZIRAN_SECCOMP_MAXIMUM);
    if (!count) {
      assert(f.count > 10);
      continue;
    }
    assert(!ziran_seccomp_build(&f, steps, count - 1));
    assert(ziran_seccomp_build(&f, steps, count) == count);
    for (int i = 0; i < 60; i++) {
      Data data = {
          (uint32_t)(pick() % 6), pick() % 16 ? f.architecture : 0x40000003, 0, {0}};
      data.call |= pick() % 8 ? 0 : 0x40000000u;
      for (size_t k = 0; k < 6; k++) {
        data.arguments[k] = number();
      }
      assert(run(steps, count, &data) == expected(&f, &data));
      decisions++;
    }
  }
  ZiranSeccompTest wrong = {6, 0, 0, 0, 0};
  ZiranSeccompRule rule = {1, &wrong, 1};
  ZiranSeccompFilter f = {ZIRAN_SECCOMP_AARCH64, 0, 1, 1, &rule, 1};
  assert(!ziran_seccomp_build(&f, steps, 100));
  wrong = (ZiranSeccompTest){0, ZIRAN_SECCOMP_BITS + 1, 0, 0, 0};
  assert(!ziran_seccomp_build(&f, steps, 100));
  printf("ok: %ld decisions\n", decisions);
  return 0;
}
