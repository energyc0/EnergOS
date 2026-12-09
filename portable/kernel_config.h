#ifndef KERNEL_CONFIG_H
#define KERNEL_CONFIG_H

// Switch context every CONTEXT_SWITCH_TICKS ticks.
#define CONTEXT_SWITCH_TICKS 50

#ifndef KERNEL_CORE_COUNT
#define KERNEL_CORE_COUNT 1
#endif

#define TASK_STACK_SIZE 512
#define NTASKS 16

#define F_CPU 16000000UL
// Timer tick in milliseconds
#define TIMER_TICK F_CPU / 1000 - 1

#define SHELL_MAX_LINE 128u
#define SHELL_MAX_ARGS 16u

// Maximum number of file descriptors globally
#define FD_NUM 16

// External memory
#define W25Q64

#define LFS_OPEN_FILE_BUF_SIZE 512

// With null-terminator
#define SYSCALL_MAX_STRING_SIZE 128
// With null-terminator
#define TASK_NAME_MAX_SIZE 32

#define UART_RX_DMA_BUFFER_SIZE 128u
#define UART_RX_RING_BUFFER_SIZE 1024u

// USART for user read/write operations
#define USART_USER USART2

// USART for transfering files between host and device
#define USART_FILE USART1

#define UART_DMA_RX_IRQ_PREEMPT_PRIORITY 0
#define UART_DMA_RX_IRQ_SUB_PRIORITY 0
#define UART_DMA_TX_IRQ_PREEMPT_PRIORITY 0
#define UART_DMA_TX_IRQ_SUB_PRIORITY 0
#define UART_DMA_RX_BUF_SIZE 256
#define UART_DMA_TX_BUF_SIZE 256

#endif
