#include "test_support.h"

extern void _start(void *param);

static unsigned calls;

void Example_Main(void *param) {
  TEST_CHECK(param == &calls);
  TEST_CHECK(++calls == 1);
}

int main(void) {
  // The return address supplied by the kernel must survive the SDK entry.
  _start(&calls);
  TEST_CHECK(calls == 1);
  TEST_PASS("SDK entry returned to its caller");
}
