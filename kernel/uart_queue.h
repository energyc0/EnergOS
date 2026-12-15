#ifndef UART_QUEUE_H
#define UART_QUEUE_H

#include <stddef.h>
#include <stdint.h>

/*
    Put characters into UART queue,
    then separate task transmits them
*/

// Init UART transmitter task.
void Uart_Queue_Init(void);

// Enqueue bytes for transmission. Returns the number of input bytes accepted.
__attribute__((section(".user_text"))) size_t
Uart_Queue_Write_Buffer(const void* data, size_t len);

// Transmit bytes immediately, bypassing the queue.
size_t Uart_Write_Direct(const void* data, size_t len);

// Transmit bytes immediately without taking any mutexes or using the queue.
// Intended for fault handlers whose task may own the queue/hardware mutex.
size_t Uart_Queue_Emergency_Write(const void* data, size_t len);

__attribute__((section(".user_text"))) size_t Uart_Queue_Write(const char* str);

__attribute__((section(".user_text"))) size_t Uart_Queue_Write_Char(char c);

#endif
