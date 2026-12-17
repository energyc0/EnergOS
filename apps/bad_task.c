#include "bad_task.h"

#include "user/io.h"

void Bad_Pointer_Task(void *param) {
  (void)param;
  Write_Str("Bad pointer task tries to write to NULL pointer!\n");
  // NOLINTNEXTLINE(clang-analyzer-core.NullDereference)
  *(volatile uint32_t *)0 = 0xDEADBEEF;
  Write_Str("MPU works wrong! :)\n");
  while (1);
}

static int Bad_Recursion(int n, const int limit) {
  Write_Int(n);
  Write_Str("\n");
  if (n == limit) return n;
  return n + Bad_Recursion(n + 1, limit);
}

void Bad_Stack_Task(void *param) {
  (void)param;
  Write_Str("Bad stack task tries to use recursion!\n");
  Bad_Recursion(0, 12345678);
  Write_Str("Guard stack works wrong! :)\n");
}