/* Run with the arguments "two words" and é. */
#include "../command-line.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void) {
  char *program = ziran_command_argument(0), *first = ziran_command_argument(1),
       *second = ziran_command_argument(2);
  int ok = program && *program && first && !strcmp(first, "two words") && second &&
           !strcmp(second, "\xc3\xa9") && !ziran_command_argument(3) &&
           !ziran_command_argument(-1);
  free(program);
  free(first);
  free(second);
  puts(ok ? "arguments passed" : "arguments failed");
  return !ok;
}
