#ifndef DEVICE_TEST_SUPPORT_H
#define DEVICE_TEST_SUPPORT_H

#include <stdint.h>

_Noreturn void Device_Fail(uint32_t line);
#define TEST_CHECK(expression)                \
  do {                                        \
    if (!(expression)) Device_Fail(__LINE__); \
  } while (0)
#define TEST_PASS(message) return 0

int device_slab_tests(void);
int device_ring_buffer_tests(void);
int device_util_tests(void);
int device_fs_tests(void);

void Device_User(void *param);
extern volatile uint32_t device_failure_line;
extern volatile uint32_t device_complete;
extern volatile uint32_t device_payload_crc;

#endif
