#include "test_support.h"

extern void _start(void *param);

// The test linker defines DATA at words 1..3 and BSS at words 5..8.
// Words 0, 4 and 9 detect writes outside the requested ranges.
const uint32_t sdk_rom[] = {0x12345678, 0xabcdef01, 0x87654321};
volatile uint32_t sdk_ram[10];
static unsigned calls;
static uint32_t poison;

void Example_Main(void *param) {
  TEST_CHECK(param == &calls);
  ++calls;
  for (unsigned i = 0; i < 10; ++i) {
    uint32_t expected = poison;
#ifndef EMPTY_SECTIONS
    if (i >= 1 && i <= 3) expected = sdk_rom[i - 1];
    if (i >= 5 && i <= 8) expected = 0;
#endif
    TEST_CHECK(sdk_ram[i] == expected);
  }
}

int main(void) {
  for (unsigned run = 1; run <= 2; ++run) {
    poison = 0xa5a50000u + run;
    for (unsigned i = 0; i < 10; ++i) sdk_ram[i] = poison;
    _start(&calls);
    TEST_CHECK(calls == run);
  }
  TEST_PASS("SDK entry initialized memory and returned to its caller");
}
