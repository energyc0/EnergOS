#ifndef FILE_RX_TX_H
#define FILE_RX_TX_H

#include <stdint.h>

#include "kernel/typedefs.h"
#include "portable/uart.h"

/*
 Transmission protocol:
    1. The sender sends a FILE_TRANSMIT_BEGIN_BYTE to indicate the start of
 transmission or FILE_RECEIVE_BEGIN_BYTE to indicate the start of receiving.
    2. The receiver sends a FILE_TRANSMIT_ACK_BYTE to acknowledge the start of
 transmission.
    3. The sender sends the length of the filename as a 1-byte unsigned integer.
    4. The receiver responds with FILE_TRANSMIT_ACK_BYTE to accept the length of
 the filename or FILE_TRANSMIT_NACK_BYTE to discard the length of the filename
 and end transmission (length > 0).
    5. The sender sends the filename of length specified in step 3.
    6. The receiver responds with FILE_TRANSMIT_ACK_BYTE to accept the filename
 or FILE_TRANSMIT_NACK_BYTE to discard the filename and end transmission (the
 filename must be compatible with the current file system) .
    7. The sender sends the file data size as a 32-bit unsigned integer.
    8. The receiver responds with FILE_TRANSMIT_ACK_BYTE to accept the file data
 size or FILE_TRANSMIT_NACK_BYTE to discard the file data size and end
 transmission (the size > 0 and must fit within the current available memory).
    9. The receiver sends FILE_TRANSMIT_BUFFER_SIZE as a 16-bit little-endian
 unsigned integer
 to the sender. The sender must respond with FILE_TRANSMIT_ACK_BYTE to
 accept the length of the chunk or FILE_TRANSMIT_NACK_BYTE to discard the given
 length of the chunk. If the sender sends FILE_TRANSMIT_NACK, then
 transmission ends.
    10. The sender must start sending data until the entire
 file using the buffer size specified. After every chunk of the
 data sender sends CRC-32/ISO-HDLC as a 32-bit little-endian integer to
 verify the integrity of the data. The
 receiver must respond with FILE_TRANSMIT_ACK_BYTE to accept the chunk or
 FILE_TRANSMIT_NACK_BYTE to discard the given chunk of data. If the receiver
 sends FILE_TRANSMIT_NACK, then sender must resend the chunk of data.
    11. The sender continues to send the next chunk of data until the entire
 file has been sent out. The last chunk of data may be less than the buffer size
 specified in step 9. The sender must send the residual data as the next chunk
 of data.

 The sender and receiver may be the MCU or the other device.
*/

#define FILE_RX_TX_BUFFER_SIZE 1024u
#define FILENAME_SIZE_BUFFER 256u
#define FILE_TRANSMIT_BEGIN_BYTE 0xAB
#define FILE_RECEIVE_BEGIN_BYTE 0xA0
#define FILE_RX_TX_ACK 0xAC
#define FILE_RX_TX_NACK 0xAD

// Initialize the UART file receiver task after FS_Init().
// Must be called in privileged mode before Scheduler_Start().
void File_RX_TX_Init(void);

// Send a file from the MCU to a file receiver.
// The caller is responsible for ensuring that the transfer is not concurrent.
// Returns 1 on success, 0 on failure.
eos_err_code_t File_Send(const char *filename);

// Send a file on a specific UART channel.
eos_err_code_t File_Send_On_Channel(uart_channel_t channel,
                                    const char *filename);

#endif