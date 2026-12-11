#include "file_rx_tx.h"

#include <stdint.h>

#include "fs.h"
#include "kassert.h"
#include "kernel/typedefs.h"
#include "scheduler.h"
#include "task.h"
#include "uart.h"
#include "util/crc32.h"

static uint8_t transfer_buffer[FILE_TRANSMIT_BUFFER_SIZE];

static int Receive_Exact(uart_channel_t channel, uint8_t *buffer,
                         uint16_t length) {
  return pUART_Receive_Blocking(channel, buffer, length, UINT32_MAX) == length;
}

static int Send_Exact(uart_channel_t channel, const uint8_t *buffer,
                      uint16_t length) {
  semaphore_binary_t sem = SEMAPHORE_BINARY_INIT();
  if (pUART_Send_DMA(channel, buffer, length, &sem) != length) return 0;
  return Kernel_Semaphore_Binary_Take(&sem) == S_SUCCESS;
}

static int Send_Response(uart_channel_t channel, uint8_t response) {
  return Send_Exact(channel, &response, sizeof(response));
}

static uint32_t Read_U32_LE(const uint8_t data[4]) {
  return (uint32_t)data[0] | ((uint32_t)data[1] << 8) |
         ((uint32_t)data[2] << 16) | ((uint32_t)data[3] << 24);
}

static int Is_Valid_Filename(const uint8_t *filename, uint8_t length) {
  if (length == 0 || (length == 1 && filename[0] == '.') ||
      (length == 2 && filename[0] == '.' && filename[1] == '.')) {
    return 0;
  }

  for (uint16_t i = 0; i < length; i++) {
    uint8_t c = filename[i];
    if (c < 0x20 || c == 0x7F || c == '/' || c == '\\') return 0;
  }
  return 1;
}

// Return valid fs_file on success, 0 on failure
static struct fs_file *Receive_And_Open_File(uart_channel_t channel) {
  uint8_t filename_length;
  if (!Receive_Exact(channel, &filename_length, sizeof(filename_length)))
    return 0;

  if (filename_length == 0) {
    (void)Send_Response(channel, FILE_TRANSMIT_NACK_BYTE);
    return 0;
  }
  if (!Send_Response(channel, FILE_TRANSMIT_ACK_BYTE)) return 0;

  uint8_t filename[FILENAME_SIZE_BUFFER];
  if (!Receive_Exact(channel, filename, filename_length)) return 0;
  filename[filename_length] = '\0';
  if (!Is_Valid_Filename(filename, filename_length)) {
    (void)Send_Response(channel, FILE_TRANSMIT_NACK_BYTE);
    return 0;
  }

  struct fs_file *file =
      FS_Open((const char *)filename, FS_O_CREAT | FS_O_RDWR | FS_O_TRUNC);
  if (file == 0) {
    (void)Send_Response(channel, FILE_TRANSMIT_NACK_BYTE);
    return 0;
  }
  if (!Send_Response(channel, FILE_TRANSMIT_ACK_BYTE)) return 0;
  return file;
}

uint32_t Receive_Valid_File_Size(uart_channel_t channel) {
  uint8_t size_bytes[sizeof(uint32_t)];
  if (!Receive_Exact(channel, size_bytes, sizeof(size_bytes))) return 0;
  uint32_t file_size = Read_U32_LE(size_bytes);
  uint32_t free_bytes = 0;
  if (file_size == 0 || FS_Get_Free_Space(&free_bytes) != 0 ||
      file_size > free_bytes) {
    (void)Send_Response(channel, FILE_TRANSMIT_NACK_BYTE);
    return 0;
  }
  if (!Send_Response(channel, FILE_TRANSMIT_ACK_BYTE)) return 0;
  return file_size;
}

// Return 1 on success, 0 on failure
static uint32_t Send_Chunk_Size(uart_channel_t channel) {
  const uint8_t chunk_size[2] = {
      (uint8_t)(FILE_TRANSMIT_BUFFER_SIZE & 0xFFu),
      (uint8_t)((FILE_TRANSMIT_BUFFER_SIZE >> 8) & 0xFFu)};
  if (!Send_Exact(channel, chunk_size, sizeof(chunk_size))) return 0;

  uint8_t response;
  if (!Receive_Exact(channel, &response, sizeof(response))) return 0;
  if (response != FILE_TRANSMIT_ACK_BYTE) return 0;

  return 1;
}

static void File_Receive(uart_channel_t channel) {
  struct fs_file *file = Receive_And_Open_File(channel);
  if (file == 0) return;

  uint32_t file_size = Receive_Valid_File_Size(channel);
  if (file_size == 0) return;

  if (Send_Chunk_Size(channel) == 0) {
    FS_Close(file);
    return;
  }
  // TODO: need to make a sign that file transfer was started and completed

  uint32_t remaining = file_size;
  while (remaining > 0) {
    uint16_t length = remaining > FILE_TRANSMIT_BUFFER_SIZE
                          ? FILE_TRANSMIT_BUFFER_SIZE
                          : (uint16_t)remaining;
    uint8_t crc_bytes[sizeof(uint32_t)];

    while (1) {
      if (!Receive_Exact(channel, transfer_buffer, length) ||
          !Receive_Exact(channel, crc_bytes, sizeof(crc_bytes))) {
        FS_Close(file);
        return;
      }

      if (CRC32(transfer_buffer, length) != Read_U32_LE(crc_bytes)) {
        if (!Send_Response(channel, FILE_TRANSMIT_NACK_BYTE)) {
          FS_Close(file);
          return;
        }
        continue;
      }

      int written = FS_Write(file, transfer_buffer, length);
      if (written != (int)length) {
        (void)Send_Response(channel, FILE_TRANSMIT_NACK_BYTE);
        FS_Close(file);
        return;
      }

      if (!Send_Response(channel, FILE_TRANSMIT_ACK_BYTE)) {
        FS_Close(file);
        return;
      }

      remaining -= length;
      break;
    }
  }

  FS_Sync(file);
  FS_Close(file);
}

// Priviliged task
static void File_RX_TX_Task(void *param) {
  (void)param;
  const uart_channel_t channel = UART_CHANNEL_FILE;
  uint8_t byte;

  while (1) {
    if (!Receive_Exact(channel, &byte, sizeof(byte))) {
      pPend_Task_Switch();
      continue;
    }

    if (byte != FILE_TRANSMIT_BEGIN_BYTE) continue;

    if (!Send_Response(channel, FILE_TRANSMIT_ACK_BYTE)) continue;
    File_Receive(channel);
  }
}

void File_RX_TX_Init(void) {
  CRC32_Init_Table();
  kassert(Task_Create("File_RX_TX", File_RX_TX_Task, 0, T_KERNEL) != 0);
}
