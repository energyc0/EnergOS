#ifndef KERNEL_CONFIG_H
#define KERNEL_CONFIG_H

#include "portable_config.h"

// Switch context every CONTEXT_SWITCH_TICKS ticks.
#define CONTEXT_SWITCH_TICKS 50

#ifndef KERNEL_CORE_COUNT
#define KERNEL_CORE_COUNT 1
#endif

#ifndef USE_MPU
// How much uint32_t canaries set on the task stack
#define STACK_CANARY_TIMES 1
#else
// 256 bytes
#define GUARD_REGION_SIZE (1 << 8)
#endif

#define TASK_STACK_SIZE 512u
#define NTASKS 16

#define F_CPU 16000000UL
// Timer tick in milliseconds
#define TIMER_TICK F_CPU / 1000 - 1

// Maximum number of file descriptors globally
#define FD_NUM 16

// Maximum number of resources owned at once
#define RM_MAX_RESOURCES 16

#define LFS_OPEN_FILE_BUF_SIZE 512

// With null-terminator
#define SYSCALL_MAX_STRING_SIZE 128
// With null-terminator
#define TASK_NAME_MAX_SIZE 32

#define UART_RX_DMA_BUFFER_SIZE 128u
#define UART_RX_RING_BUFFER_SIZE 1024u

#define UART_DMA_RX_IRQ_PREEMPT_PRIORITY 0
#define UART_DMA_RX_IRQ_SUB_PRIORITY 0
#define UART_DMA_TX_IRQ_PREEMPT_PRIORITY 0
#define UART_DMA_TX_IRQ_SUB_PRIORITY 0
#define UART_DMA_RX_BUF_SIZE 256
#define UART_DMA_TX_BUF_SIZE 256

// Size of the buffer used to load executables into MCU memory.
#define ENX_LOAD_BUFFER_SIZE 256

#endif
