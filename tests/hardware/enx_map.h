#ifndef TEST_ENX_MAP_H
#define TEST_ENX_MAP_H
#include "memory_map.h"
// QEMU flash cannot be programmed via the STM32F411 controller.
#undef ENERGOS_USER0_FLASH_BASE
#define ENERGOS_USER0_FLASH_BASE 0x20014000u
#endif
