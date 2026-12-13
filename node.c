#include "facts.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

/* The process and console objects that programs written for Node expect.
   Arguments, the environment and the pending exit status come from the
   process service. Output uses the C standard streams. */
static zx_value text(const char *value) {
  return zxv_string(value);
}

static zx_value host(zx_value request) {
  return zxv_call1(zxv_value_service("process"), request);
}

static int missing(zx_value value) {
  return zxv_equal(value, zxv_undefined()) || zxv_equal(value, zxv_null());
}

static int is_object(zx_value value) {
  return !zxv_equal(value, zxv_null()) && zxv_equal(zxv_typeof(value), text("object"));
}

/* Write a string as UTF-8. An unpaired surrogate becomes U+FFFD. */
static void emit(FILE *stream, zx_value value) {
  double length = zxv_length(value);
  for (double i = 0; i < length; i++) {
    unsigned code = (unsigned)zxv_char_code(value, i);
    if (code >= 0xd800 && code <= 0xdbff && i + 1 < length) {
      unsigned low = (unsigned)zxv_char_code(value, i + 1);
      if (low >= 0xdc00 && low <= 0xdfff) {
        code = 0x10000 + ((code - 0xd800) << 10) + (low - 0xdc00);
        i++;
      }
    }
    if (code >= 0xd800 && code <= 0xdfff) {
      code = 0xfffd;
    }
    if (code < 0x80) {
      fputc((int)code, stream);
    } else if (code < 0x800) {
      fputc((int)(0xc0 | (code >> 6)), stream);
      fputc((int)(0x80 | (code & 63)), stream);
    } else if (code < 0x10000) {
      fputc((int)(0xe0 | (code >> 12)), stream);
      fputc((int)(0x80 | ((code >> 6) & 63)), stream);
      fputc((int)(0x80 | (code & 63)), stream);
    } else {
      fputc((int)(0xf0 | (code >> 18)), stream);
      fputc((int)(0x80 | ((code >> 12) & 63)), stream);
      fputc((int)(0x80 | ((code >> 6) & 63)), stream);
      fputc((int)(0x80 | (code & 63)), stream);
    }
  }
}

static FILE *channel(zx_value number) {
  return zxv_as_number(number) == 2 ? stderr : stdout;
}

/* Strings print as they are and errors print their stack. Other objects
   print as JSON text. */
static zx_value shown(zx_value value) {
  if (zxv_is_string(value)) {
    return value;
  }
  if (is_object(value)) {
    zx_value stack = zxv_get(value, text("stack"));
    if (zxv_is_string(stack)) {
      return stack;
    }
    zx_value message = zxv_get(value, text("message"));
    if (zxv_is_string(message)) {
      zx_value name = zxv_get(value, text("name"));
      return zxv_concat(
          zxv_concat(zxv_is_string(name) ? name : text("Error"), text(": ")), message);
    }
    return zxv_json_stringify(value);
  }
  return zxv_to_string(value);
}

static zx_value print_line(zx_value stream_number, zx_value arguments) {
  FILE *stream = channel(stream_number);
  for (double i = 0; i < zxv_length(arguments); i++) {
    if (i) {
      fputc(' ', stream);
    }
    emit(stream, shown(zxv_get(arguments, zxv_number(i))));
  }
  fputc('\n', stream);
  fflush(stream);
  return zxv_undefined();
}

zx_value zx_node_console(void) {
  zx_value out = zxv_bind(print_line, zxv_number(1));
  zx_value error = zxv_bind(print_line, zxv_number(2));
  return zxv_record("log", out, "info", out, "debug", out, "warn", error, "error",
                    error);
}

static zx_value write_text(zx_value stream_number, zx_value arguments) {
  FILE *stream = channel(stream_number);
  emit(stream, zxv_to_string(zxv_get(arguments, zxv_number(0))));
  fflush(stream);
  return zxv_boolean(1);
}

/* The operating system keeps the low eight bits of an exit status. */
static double exit_status(zx_value code) {
  if (missing(code)) {
    return 0;
  }
  double number = zxv_is_number(code) ? zxv_as_number(code) : NAN;
  if (floor(number) != number || isinf(number)) {
    zxv_throw(zxv_error(text("The \"code\" argument must be an integer")));
  }
  double status = fmod(number, 256);
  return status < 0 ? status + 256 : status;
}

static zx_value read_exit_code(zx_value state, zx_value arguments) {
  (void)arguments;
  return zxv_get(state, text("exitCode"));
}

static zx_value write_exit_code(zx_value state, zx_value arguments) {
  zx_value code = zxv_get(arguments, zxv_number(0));
  host(zxv_record("exitCode", zxv_number(exit_status(code))));
  zxv_set(state, text("exitCode"), code);
  return zxv_undefined();
}

static zx_value exit_now(zx_value state, zx_value arguments) {
  zx_value code = zxv_get(arguments, zxv_number(0));
  exit((int)exit_status(missing(code) ? zxv_get(state, text("exitCode")) : code));
  return zxv_undefined();
}

/* Node puts the executable first and the absolute program path second. */
static zx_value arguments(zx_value executable) {
  zx_value words = host(zxv_null());
  if (!zxv_is_array(words) || !zxv_length(words)) {
    zxv_throw(text("Unavailable process arguments"));
  }
  zx_value resolve = zxv_call0(zxv_import("./path.c", "zx_path_resolver"));
  zx_value program = zxv_call1(resolve, zxv_get(words, zxv_number(0)));
  zx_value result = zxv_list(zxv_is_string(executable) ? executable : program, program);
  for (double i = 1; i < zxv_length(words); i++) {
    zxv_method1(result, "push", zxv_get(words, zxv_number(i)));
  }
  return result;
}

zx_value zx_node_process(void) {
  zx_value environment = process_fact(text("environment"));
  if (!is_object(environment)) {
    zxv_throw(text("Unavailable process fact: environment"));
  }
  zx_value executable = process_fact(text("execPath"));
  zx_value state = zxv_record("exitCode", zxv_undefined());
  zx_value process =
      zxv_record("argv", arguments(executable), "env", environment, "exit",
                 zxv_bind(exit_now, state), "stdout",
                 zxv_record("write", zxv_bind(write_text, zxv_number(1))), "stderr",
                 zxv_record("write", zxv_bind(write_text, zxv_number(2))));
  if (zxv_is_string(executable)) {
    zxv_set(process, text("execPath"), executable);
  }
  zx_value pid = process_fact(text("pid"));
  if (zxv_is_number(pid)) {
    zxv_set(process, text("pid"), pid);
  }
  zxv_define_property(process, text("exitCode"),
                      zxv_record("get", zxv_bind(read_exit_code, state), "set",
                                 zxv_bind(write_exit_code, state), "enumerable",
                                 zxv_boolean(1), "configurable", zxv_boolean(1)));
  return process;
}
