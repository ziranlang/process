#include "../windows.c"
#include <assert.h>

int main(void) {
  int count;
  WCHAR **words = arguments(&count);
  assert(words && count == 4 && words[0][0]);
  assert(!wcscmp(words[1], L"--photos-comparison-phone"));
  assert(!wcscmp(words[2], L"two words") && !words[3][0]);
  LocalFree(words);
  WCHAR *path = executable();
  assert(path && wcsstr(path, L"facts.exe"));
  free(path);
  WCHAR value[512];
  wmemset(value, 0x03B1, 511);
  value[511] = 0;
  assert(SetEnvironmentVariableW(L"ZxTest", value));
  WCHAR *read = environment(L"ZXTEST!", 6);
  assert(read && !wcscmp(read, value));
  free(read);
  assert(!environment(L"ZxTest\0X", 8));
  assert(SetEnvironmentVariableW(L"ZxTest", L""));
  read = environment(L"ZxTest", 6);
  assert(read && !*read);
  free(read);
  assert(SetEnvironmentVariableW(L"ZxTest", NULL));
  assert(!environment(L"ZxTest", 6));
  puts("PASS Windows launch arguments, path and Unicode environment");
}
