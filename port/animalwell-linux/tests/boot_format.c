#include "boot_format.h"
#include <assert.h>
#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint64_t bits(double value) {
  uint64_t result;
  memcpy(&result, &value, sizeof(result));
  return result;
}
static int utf16_equal(const uint16_t *left, const uint16_t *right) {
  while (*left && *left == *right) {
    ++left;
    ++right;
  }
  return *left == *right;
}
int main(void) {
  char output[256];
  uint16_t wide[256];
  uint64_t args[16] = {0};
  args[0] = (uint64_t)(int64_t)-7;
  args[1] = 0x12345678ffffffffull;
  args[2] = 1234567890123ull;
  args[3] = (uint64_t)(int64_t)-129;
  assert(aw_win64_format(0, output, sizeof(output), "%+05d %lu %I64u %hhd",
                         args) == 34);
  assert(!strcmp(output, "-0007 4294967295 1234567890123 127"));
  args[0] = (uint64_t)(int64_t)-9;
  args[1] = 3;
  args[2] = bits(1.25);
  assert(aw_win64_format(32, output, sizeof(output), "%*.*f", args) == 9);
  assert(!strcmp(output, "1.250    "));
  args[0] = bits(1.25);
  assert(aw_win64_format(0, output, sizeof(output), "%.1f", args) == 3);
  assert(!strcmp(output, "1.3"));
  assert(aw_win64_format(32, output, sizeof(output), "%.1f", args) == 3);
  assert(!strcmp(output, "1.2"));
  args[0] = bits(-1.25);
  assert(aw_win64_format(0, output, sizeof(output), "%.1f", args) == 4);
  assert(!strcmp(output, "-1.3"));
  args[0] = bits(1.0);
  assert(aw_win64_format(16 | 32, output, sizeof(output), "%.1e", args) == 8);
  assert(!strcmp(output, "1.0e+000"));
  assert(aw_win64_format(16 | 32, output, sizeof(output), "%12.1e", args) ==
         12);
  assert(!strcmp(output, "    1.0e+000"));
  assert(aw_win64_format(16 | 32, output, sizeof(output), "%-12.1e", args) ==
         12);
  assert(!strcmp(output, "1.0e+000    "));
  assert(aw_win64_format(16 | 32, output, sizeof(output), "%012.1e", args) ==
         12);
  assert(!strcmp(output, "00001.0e+000"));
  assert(aw_win64_format(16 | 32, output, sizeof(output), "%+012.1e", args) ==
         12);
  assert(!strcmp(output, "+0001.0e+000"));
  args[0] = 0x123;
  assert(aw_win64_format(0, output, sizeof(output), "%p", args) == 16);
  assert(!strcmp(output, "0000000000000123"));
  assert(aw_win64_format(0, output, 4, "abcdef", NULL) == -2);
  assert(!strcmp(output, "abc"));
  assert(aw_win64_format(2, output, 4, "abcdef", NULL) == 6);
  assert(!strcmp(output, "abc"));
  memset(output, '!', sizeof(output));
  assert(aw_win64_format(1, output, 4, "abcd", NULL) == 4);
  assert(!memcmp(output, "abcd!", 5));
  assert(aw_win64_format(1, output, 4, "abcdef", NULL) == -1);
  assert(!memcmp(output, "abcd!", 5));
  assert(aw_win64_format(2, NULL, 0, "abcdef", NULL) == 6);
  assert(aw_win64_format(0, output, 4, "%", NULL) == -1);
  assert(output[0] == 0);
  const uint16_t path_format[] = {'%', 's', '/', '%', 's', 0};
  const uint16_t first[] = {'g', 'a', 'm', 'e', 0};
  const uint16_t second[] = {'s', 'a', 'v', 'e', 0};
  const uint16_t expected[] = {'g', 'a', 'm', 'e', '/', 's', 'a', 'v', 'e', 0};
  args[0] = (uintptr_t)first;
  args[1] = (uintptr_t)second;
  assert(aw_win64_wformat(4, wide, 256, path_format, args) == 9);
  assert(utf16_equal(wide, expected));
  args[0] = (uintptr_t) "narrow";
  const uint16_t standard_wide_s[] = {'%', 's', 0};
  const uint16_t wide_narrow[] = {'n', 'a', 'r', 'r', 'o', 'w', 0};
  assert(aw_win64_wformat(0, wide, 256, standard_wide_s, args) == 6);
  assert(utf16_equal(wide, wide_narrow));
  const uint16_t wide_format[] = {'%', 'l', 's', 0};
  const uint16_t emoji[] = {0x00e9, 0xd83d, 0xde00, 0};
  args[0] = (uintptr_t)emoji;
  assert(aw_win64_format(0, output, 256, "%ls", args) == 6);
  assert(!strcmp(output, "\xc3\xa9\xf0\x9f\x98\x80"));
  assert(aw_win64_format(0, output, 256, "%.3ls", args) == 2);
  assert(!strcmp(output, "\xc3\xa9"));
  const uint16_t narrow_to_wide[] = {'%', 'h', 's', 0};
  args[0] = (uintptr_t) "\xc3\xa9\xf0\x9f\x98\x80";
  assert(aw_win64_wformat(0, wide, 256, narrow_to_wide, args) == 3);
  assert(utf16_equal(wide, emoji));
  args[0] = (uintptr_t)emoji;
  assert(aw_win64_wformat(0, wide, 2, wide_format, args) == -2);
  assert(wide[0] == 0x00e9 && wide[1] == 0);
  args[0] = 3;
  args[1] = (uint64_t)(int64_t)-1;
  args[2] = (uintptr_t) "abcde";
  assert(aw_win64_format(0, output, 256, "%*.*s", args) == 5);
  assert(!strcmp(output, "abcde"));
  args[0] = (uintptr_t) "level";
  args[1] = 7;
  memset(output, '!', sizeof(output));
  assert(aw_win64_format(0x25, output, SIZE_MAX, "%s-%02u", args) == 8);
  assert(!strcmp(output, "level-07") && output[9] == '!');
  const uint16_t dynamic_wide[] = {'%', '*', '.', '*', 's', 0};
  args[0] = 8;
  args[1] = 2;
  args[2] = (uintptr_t)first;
  assert(aw_win64_wformat(0x24, wide, SIZE_MAX, dynamic_wide, args) == 8);
  const uint16_t dynamic_expected[] = {' ', ' ', ' ', ' ', ' ',
                                       ' ', 'g', 'a', 0};
  assert(utf16_equal(wide, dynamic_expected));
  int count = 77;
  args[0] = (uintptr_t)&count;
  assert(aw_win64_format(0, output, 256, "%n", args) == -1 && count == 77);
  args[0] = (uintptr_t) "\xc0\x80";
  errno = 0;
  assert(aw_win64_wformat(0, wide, 256, narrow_to_wide, args) == -1 &&
         errno == EILSEQ);
  const uint16_t bounded[] = {'x'};
  args[0] = (uintptr_t)bounded;
  assert(aw_win64_format(0, output, sizeof(output), "%.1ls", args) == 1);
  assert(!strcmp(output, "x"));
  const uint16_t zero_precision[] = {'%', '.', '0', 'h', 's', 0};
  args[0] = 1;
  assert(aw_win64_wformat(0, wide, 256, zero_precision, args) == 0);
  assert(wide[0] == 0);
  char long_text[200];
  memset(long_text, 'a', 199);
  long_text[199] = 0;
  args[0] = (uintptr_t)long_text;
  assert(aw_win64_wformat(0, wide, 256, narrow_to_wide, args) == 199);
  assert(wide[198] == 'a' && wide[199] == 0);
  args[0] = (uint64_t)(int64_t)INT32_MIN;
  errno = 0;
  assert(aw_win64_format(0, output, 256, "%*s", args) == -1);
  assert(errno == EOVERFLOW);
  puts("PASS: UTF-16 and narrow formatting, LLP64/Win64 slots, dynamic "
       "width/precision, rounding, pointer, truncation, encoding and invalid "
       "formats");
  return 0;
}
