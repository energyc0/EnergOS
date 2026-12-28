#ifndef PORTABLE_CONFIG_H
#define PORTABLE_CONFIG_H

#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error "EnergOS requires little-endian for ARM Cortex-M4"
#endif

#define KERNEL_CORE_COUNT 1

// External memory
#define W25Q64

// USART for user read/write operations
#define USART_USER USART2

// USART for transfering files between host and device
#define USART_FILE USART1

#define MAX_EXECUTABLE_SIZE

#define USE_MPU

// 256 bytes
#define MPU_RASR_SIZE 7

#define PORTABLE_MPU_CONFIG_HEADER "portable/stm32f411re/mpu.h"

#endif