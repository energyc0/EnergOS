#ifndef KASSERT_H
#define KASSERT_H

#include "portable/irq.h"
#include "portable/uart.h"
#include "util/string.h"

#define STRINGIFY(x) #x
#define TOSTRING(x) STRINGIFY(x)

#define Panic(msg)                                                          \
  do {                                                                      \
    pDisable_IRQ();                                                         \
    pUART_Send_Emergency(UART_CHANNEL_USER, (const uint8_t*)"PANIC! ", 7u); \
    pUART_Send_Emergency(UART_CHANNEL_USER, (const uint8_t*)(msg),          \
                         strlen(msg));                                      \
    pUART_Send_Emergency(UART_CHANNEL_USER, (const uint8_t*)"\n\r", 2u);    \
    while (1);                                                              \
  } while (0)

#define kassert(expr)                                       \
  do {                                                      \
    if (!(expr))                                            \
      Panic("Assertion failed: " #expr " on file " __FILE__ \
            " and line " TOSTRING(__LINE__));               \
  } while (0)

#endif