#include "seccomp.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <ziran_value.h>

static _Noreturn void seccomp_fail(const char *message) {
  zxv_throw(zxv_concat(zxv_string("seccomp filter: "), zxv_string(message)));
  abort();
}

static int seccomp_absent(zx_value value) {
  return zxv_equal(value, zxv_undefined()) || zxv_equal(value, zxv_null());
}

/* A whole number from 0 to `most`. */
static double seccomp_number(zx_value value, double most, const char *message) {
  double number = zxv_is_number(value) ? zxv_as_number(value) : -1;
  if (!(number >= 0 && number <= most && number == floor(number))) {
    seccomp_fail(message);
  }
  return number;
}

static uint32_t seccomp_action(zx_value value) {
  if (zxv_equal(value, zxv_string("allow"))) {
    return ZIRAN_SECCOMP_ALLOW;
  }
  if (zxv_equal(value, zxv_string("kill"))) {
    return ZIRAN_SECCOMP_KILL;
  }
  const char *message = "an action is \"allow\", \"kill\" or an errno from 1 to 4095";
  double number = seccomp_number(value, 4095, message);
  if (number < 1) {
    seccomp_fail(message);
  }
  return ZIRAN_SECCOMP_ERROR((uint32_t)number);
}

static uint32_t seccomp_architecture(zx_value name) {
  if (zxv_equal(name, zxv_string("x86_64"))) {
    return ZIRAN_SECCOMP_X86_64;
  }
  if (zxv_equal(name, zxv_string("aarch64"))) {
    return ZIRAN_SECCOMP_AARCH64;
  }
  if (!zxv_equal(name, zxv_string("riscv64"))) {
    seccomp_fail("the architecture is x86_64, aarch64 or riscv64");
  }
  return ZIRAN_SECCOMP_RISCV64;
}

static ZiranSeccompTest seccomp_test(zx_value value) {
  /* In the order of the enumeration. */
  static const char *const names[] = {"==", "!=", "<", "<=", ">", ">=", "&"};
  const double exact = 9007199254740991.0;
  zx_value compare = zxv_get(value, zxv_string("compare"));
  zx_value mask = zxv_get(value, zxv_string("mask"));
  ZiranSeccompTest test = {0};
  while (test.compare < 7 && !zxv_equal(compare, zxv_string(names[test.compare]))) {
    test.compare++;
  }
  if (test.compare == 7) {
    seccomp_fail("a comparison is ==, !=, <, <=, >, >= or &");
  }
  if (test.compare == ZIRAN_SECCOMP_BITS) {
    test.mask = (uint64_t)seccomp_number(mask, exact, "the comparison & needs a mask");
  } else if (!seccomp_absent(mask)) {
    seccomp_fail("only the comparison & has a mask");
  }
  test.argument = (uint8_t)seccomp_number(zxv_get(value, zxv_string("argument")), 5,
                                          "arguments have the numbers 0 to 5");
  test.value = (uint64_t)seccomp_number(zxv_get(value, zxv_string("value")), exact,
                                        "a value is a whole number below 2^53");
  test.wide = (uint8_t)zxv_truth(zxv_get(value, zxv_string("wide")));
  if (!test.wide && (test.value > UINT32_MAX || test.mask > UINT32_MAX)) {
    seccomp_fail("a value above 32 bits needs wide");
  }
  return test;
}

static zx_value seccomp_filter(zx_value architecture, zx_value rules, zx_value matched,
                               zx_value otherwise, zx_value refuse_x32) {
  /* Each rule needs at least two steps, so more rules never fit. */
  enum { RULES = ZIRAN_SECCOMP_MAXIMUM / 2, TESTS = ZIRAN_SECCOMP_MAXIMUM };

  ZiranSeccompFilter filter = {.architecture = seccomp_architecture(architecture),
                               .matched = seccomp_action(matched),
                               .otherwise = seccomp_action(otherwise),
                               .refuse_x32 = zxv_truth(refuse_x32)};
  if (!zxv_is_array(rules) || zxv_length(rules) > RULES) {
    seccomp_fail("the rules must be an array of at most 2048");
  }
  /* Values are checked before anything is allocated, because errors do not return. */
  size_t total = 0;
  filter.count = (size_t)zxv_length(rules);
  for (size_t i = 0; i < filter.count; i++) {
    zx_value rule = zxv_get(rules, zxv_number((double)i));
    zx_value tests = zxv_get(rule, zxv_string("tests"));
    seccomp_number(zxv_get(rule, zxv_string("call")), UINT32_MAX,
                   "a rule needs the number of its call");
    if (seccomp_absent(tests)) {
      continue;
    }
    if (!zxv_is_array(tests) || zxv_length(tests) > ZIRAN_SECCOMP_TESTS) {
      seccomp_fail("tests must be an array of at most 32");
    }
    for (size_t k = 0; k < (size_t)zxv_length(tests); k++, total++) {
      (void)seccomp_test(zxv_get(tests, zxv_number((double)k)));
    }
  }
  if (total > TESTS) {
    seccomp_fail("more than 4096 steps");
  }
  ZiranSeccompRule *list = malloc((filter.count + 1) * sizeof *list);
  ZiranSeccompTest *all = malloc((total + 1) * sizeof *all);
  ZiranSeccompStep *steps = malloc(ZIRAN_SECCOMP_MAXIMUM * sizeof *steps);
  size_t count = 0, used = 0;
  if (list && all && steps) {
    for (size_t i = 0; i < filter.count; i++) {
      zx_value rule = zxv_get(rules, zxv_number((double)i));
      zx_value tests = zxv_get(rule, zxv_string("tests"));
      list[i].call = (uint32_t)zxv_as_number(zxv_get(rule, zxv_string("call")));
      list[i].tests = all + used;
      list[i].count = seccomp_absent(tests) ? 0 : (size_t)zxv_length(tests);
      for (size_t k = 0; k < list[i].count; k++) {
        all[used++] = seccomp_test(zxv_get(tests, zxv_number((double)k)));
      }
    }
    /* Put the rules of each call together, without changing their order otherwise. */
    for (size_t i = 1; i < filter.count; i++) {
      ZiranSeccompRule rule = list[i];
      size_t at = i;
      while (at && list[at - 1].call > rule.call) {
        list[at] = list[at - 1];
        at--;
      }
      list[at] = rule;
    }
    filter.rules = list;
    count = ziran_seccomp_build(&filter, steps, ZIRAN_SECCOMP_MAXIMUM);
  }
  free(list);
  free(all);
  if (!count) {
    free(steps);
    seccomp_fail(steps ? "more than 4096 steps" : "out of memory");
  }
  zx_value bytes = zxv_new_bytes(zxv_number((double)(count * 8)));
  for (size_t i = 0; i < count; i++) {
    const ZiranSeccompStep *s = &steps[i];
    uint64_t word = (uint64_t)s->value << 32 | (uint32_t)s->no << 24 |
                    (uint32_t)s->yes << 16 | s->code;
    for (size_t k = 0; k < 8; k++) {
      zxv_set(bytes, zxv_number((double)(i * 8 + k)),
              zxv_number((double)(word >> 8 * k & 255)));
    }
  }
  free(steps);
  return bytes;
}

static void zx_module_init(void) {
  zxv_type_source(
      "export type Action = \"allow\" | \"kill\" | number;\n"
      "export interface Test { argument: number; compare: \"==\" | \"!=\" | \"<\" | "
      "\"<=\" | \">\" | \">=\" | \"&\"; value: number; mask?: number; wide?: boolean; "
      "}\n"
      "export interface Rule { call: number; tests?: Test[]; }\n"
      "export declare const filter: (architecture: \"x86_64\" | \"aarch64\" | "
      "\"riscv64\", rules: Rule[], matched: Action, otherwise: Action, refuseX32?: "
      "boolean) => Uint8Array;\n");
  zxv_export("filter", zxv_callback(seccomp_filter));
}
