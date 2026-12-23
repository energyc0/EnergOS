#include <stddef.h>
#include <stdint.h>
#include <limits.h>

#include "test_support.h"
#include "util/crc32.h"
#include "util/string.h"
#include "util/util.h"

static void Test_Lengths(void) {
  TEST_CHECK(strlen("") == 0);
  TEST_CHECK(strlen("EnergOS") == 7);
  TEST_CHECK(strnlen("EnergOS", 0) == 0);
  TEST_CHECK(strnlen("EnergOS", 3) == 3);
  TEST_CHECK(strnlen("EnergOS", 64) == 7);
  TEST_CHECK(strnlen("ab\0cd", 4) == 2);
}

static void Test_String_Copy(void) {
  char destination[16];
  char *result = strcpy(destination, "copy");
  TEST_CHECK(result == destination);
  TEST_CHECK(destination[0] == 'c' && destination[1] == 'o');
  TEST_CHECK(destination[2] == 'p' && destination[3] == 'y');
  TEST_CHECK(destination[4] == '\0');

  char empty[] = "unchanged";
  strcpy(empty, "");
  TEST_CHECK(empty[0] == '\0');

  char bounded[8];
  for (size_t i = 0; i < sizeof(bounded); ++i) bounded[i] = (char)0xA5;
  TEST_CHECK(strlcpy(bounded, "hello", 0) == 5);
  TEST_CHECK(bounded[0] == (char)0xA5);

  TEST_CHECK(strlcpy(bounded, "hello", sizeof(bounded)) == 5);
  TEST_CHECK(strcmp(bounded, "hello") == 0);

  TEST_CHECK(strlcpy(bounded, "longer than buffer", 4) == 18);
  TEST_CHECK(memcmp(bounded, "lon\0", 4) == 0);

  char one[1];
  TEST_CHECK(strlcpy(one, "nonempty", sizeof(one)) == 8);
  TEST_CHECK(one[0] == '\0');
}

static void Test_String_Search(void) {
  const char *text = "a\0b";
  TEST_CHECK(strchr("EnergOS", 'O') == &"EnergOS"[5]);
  TEST_CHECK(strchr("EnergOS", 'z') == 0);
  TEST_CHECK(strchr("EnergOS", '\0') == &"EnergOS"[7]);
  TEST_CHECK(strchr(text, 'b') == 0);
  TEST_CHECK(strchr("abc", (int)-1) == 0);

  TEST_CHECK(strspn("aaab12", "ab") == 4);
  TEST_CHECK(strspn("", "abc") == 0);
  TEST_CHECK(strspn("abc", "") == 0);
  TEST_CHECK(strcspn("abcXYZ", "XYZ") == 3);
  TEST_CHECK(strcspn("abc", "") == 3);
  TEST_CHECK(strcspn("", "abc") == 0);
}

static void Test_String_Comparison(void) {
  TEST_CHECK(strcmp("", "") == 0);
  TEST_CHECK(strcmp("abc", "abc") == 0);
  TEST_CHECK(strcmp("abc", "abd") < 0);
  TEST_CHECK(strcmp("abd", "abc") > 0);
  TEST_CHECK(strcmp("a", "abc") < 0);
  TEST_CHECK(strcmp("a", "a") == 0);

  TEST_CHECK(strncmp("abc", "abd", 2) == 0);
  TEST_CHECK(strncmp("abc", "abd", 3) < 0);
  TEST_CHECK(strncmp("abc", "xyz", 0) == 0);
  TEST_CHECK(strncmp("", "", 5) == 0);
  TEST_CHECK(strncmp("a", "", 1) > 0);
  TEST_CHECK(strncmp("", "a", 1) < 0);
}

static void Test_Memory(void) {
  unsigned char source[] = {0, 1, 2, 3, 255};
  unsigned char destination[sizeof(source)];
  for (size_t i = 0; i < sizeof(destination); ++i) destination[i] = 0xA5;

  TEST_CHECK(memcpy(destination, source, sizeof(source)) == destination);
  TEST_CHECK(memcmp(destination, source, sizeof(source)) == 0);
  TEST_CHECK(memcmp(source, destination, sizeof(source)) == 0);
  TEST_CHECK(memcpy(destination, source, 0) == destination);

  unsigned char values[] = {1, 2, 3, 4};
  TEST_CHECK(memset(values, 0, sizeof(values)) == values);
  for (size_t i = 0; i < sizeof(values); ++i) TEST_CHECK(values[i] == 0);
  TEST_CHECK(memcmp(source, destination, 0) == 0);

  unsigned char left[] = {0, 255};
  unsigned char right[] = {0, 128};
  TEST_CHECK(memcmp(left, right, sizeof(left)) > 0);
  TEST_CHECK(memcmp(right, left, sizeof(right)) < 0);
}

static void Test_Integer_Formatting(void) {
  char buffer[32];

  TEST_CHECK(itoa(0, buffer, sizeof(buffer)) == 1);
  TEST_CHECK(strcmp(buffer, "0") == 0);
  TEST_CHECK(itoa(12345, buffer, sizeof(buffer)) == 5);
  TEST_CHECK(strcmp(buffer, "12345") == 0);
  TEST_CHECK(itoa(-12345, buffer, sizeof(buffer)) == 6);
  TEST_CHECK(strcmp(buffer, "-12345") == 0);
  TEST_CHECK(itoa(INT32_MIN, buffer, sizeof(buffer)) == 11);
  TEST_CHECK(strcmp(buffer, "-2147483648") == 0);
  TEST_CHECK(itoa(INT32_MAX, buffer, sizeof(buffer)) == 10);
  TEST_CHECK(strcmp(buffer, "2147483647") == 0);

  TEST_CHECK(itoa(12345, buffer, 4) == 5);
  TEST_CHECK(strcmp(buffer, "123") == 0);
  TEST_CHECK(itoa(-12345, buffer, 4) == 6);
  TEST_CHECK(strcmp(buffer, "-12") == 0);
  TEST_CHECK(itoa(12345, buffer, 1) == 5);
  TEST_CHECK(buffer[0] == '\0');
  TEST_CHECK(itoa(12345, 0, 0) == 5);

  TEST_CHECK(itox(0u, buffer, sizeof(buffer)) == 10);
  TEST_CHECK(strcmp(buffer, "0x00000000") == 0);
  TEST_CHECK(itox(UINT32_MAX, buffer, sizeof(buffer)) == 10);
  TEST_CHECK(strcmp(buffer, "0xFFFFFFFF") == 0);
  TEST_CHECK(itox(0x12AB34CDu, buffer, sizeof(buffer)) == 10);
  TEST_CHECK(strcmp(buffer, "0x12AB34CD") == 0);

  TEST_CHECK(itox(0x12AB34CDu, buffer, 4) == 10);
  TEST_CHECK(strcmp(buffer, "0x1") == 0);
  TEST_CHECK(itox(0x12AB34CDu, buffer, 1) == 10);
  TEST_CHECK(buffer[0] == '\0');
  TEST_CHECK(itox(0xFFFFFFFFu, 0, 0) == 10);
}

static void Test_CRC32(void) {
  static const uint8_t input[] = "123456789";
  TEST_CHECK(CRC32_Compute(input, sizeof(input) - 1) == 0xCBF43926u);
  TEST_CHECK(CRC32_Compute(0, 0) == 0);
}

int main(void) {
  Test_Lengths();
  Test_String_Copy();
  Test_String_Search();
  Test_String_Comparison();
  Test_Memory();
  Test_Integer_Formatting();
  Test_CRC32();
  TEST_PASS("util tests passed");
}
