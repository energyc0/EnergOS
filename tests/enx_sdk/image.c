#include "user/syscall.h"

static volatile uint32_t initialized = 0x12345678;
static volatile uint32_t cleared[70];

int main(void) {
  if (initialized == 0x12345678 && cleared[69] == 0) cleared[0] = Get_Tid();
  return 0;
}
