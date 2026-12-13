#include "file_rx_tx.h"

#include <stddef.h>
#include <stdint.h>

#include "fs.h"
#include "kassert.h"
#include "kernel/typedefs.h"
#include "scheduler.h"
#include "string.h"
#include "task.h"
#include "uart.h"
#include "util/crc32.h"

static uint8_t transfer_buffer[FILE_RX_TX_BUFFER_SIZE];
static uint8_t transfer_filename[FILENAME_SIZE_BUFFER];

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

static void Write_U32_LE(uint8_t data[4], uint32_t value) {
  data[0] = (uint8_t)value;
  data[1] = (uint8_t)(value >> 8);
  data[2] = (uint8_t)(value >> 16);
  data[3] = (uint8_t)(value >> 24);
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

static int Receive_Filename_Length(uart_channel_t channel,
                                   uint8_t *filename_length) {
  if (!Receive_Exact(channel, filename_length, sizeof(*filename_length)))
    return 0;
  if (*filename_length == 0) {
    (void)Send_Response(channel, FILE_RX_TX_NACK);
    return 0;
  }
  return Send_Response(channel, FILE_RX_TX_ACK);
}

static int Receive_Filename(uart_channel_t channel, uint8_t filename_length) {
  if (!Receive_Exact(channel, transfer_filename, filename_length)) return 0;
  transfer_filename[filename_length] = '\0';
  if (!Is_Valid_Filename(transfer_filename, filename_length)) {
    (void)Send_Response(channel, FILE_RX_TX_NACK);
    return 0;
  }
  return 1;
}

static uint32_t Receive_Valid_File_Size(uart_channel_t channel) {
  uint8_t size_bytes[sizeof(uint32_t)];
  if (!Receive_Exact(channel, size_bytes, sizeof(size_bytes))) return 0;

  uint32_t file_size = Read_U32_LE(size_bytes);
  uint32_t free_bytes = 0;
  if (file_size == 0 || FS_Get_Free_Space(&free_bytes) != 0 ||
      file_size > free_bytes) {
    (void)Send_Response(channel, FILE_RX_TX_NACK);
    return 0;
  }
  if (!Send_Response(channel, FILE_RX_TX_ACK)) return 0;
  return file_size;
}

static int Send_Chunk_Size(uart_channel_t channel) {
  const uint8_t size_bytes[2] = {
      (uint8_t)(FILE_RX_TX_BUFFER_SIZE & 0xFFu),
      (uint8_t)((FILE_RX_TX_BUFFER_SIZE >> 8) & 0xFFu)};
  if (!Send_Exact(channel, size_bytes, sizeof(size_bytes))) return 0;

  uint8_t response;
  if (!Receive_Exact(channel, &response, sizeof(response))) return 0;
  return response == FILE_RX_TX_ACK;
}

static struct fs_file *Receive_And_Open_File(uart_channel_t channel) {
  uint8_t filename_length;
  if (!Receive_Filename_Length(channel, &filename_length)) return 0;
  if (!Receive_Filename(channel, filename_length)) return 0;

  struct fs_file *file = FS_Open((const char *)transfer_filename,
                                 FS_O_CREAT | FS_O_RDWR | FS_O_TRUNC);
  if (file == 0) {
    (void)Send_Response(channel, FILE_RX_TX_NACK);
    return 0;
  }
  if (!Send_Response(channel, FILE_RX_TX_ACK)) {
    FS_Close(file);
    return 0;
  }
  return file;
}

static int Receive_And_Write_Chunk(uart_channel_t channel, struct fs_file *file,
                                   uint16_t length) {
  uint8_t crc_bytes[sizeof(uint32_t)];
  if (!Receive_Exact(channel, transfer_buffer, length) ||
      !Receive_Exact(channel, crc_bytes, sizeof(crc_bytes))) {
    return 0;
  }
  if (CRC32(transfer_buffer, length) != Read_U32_LE(crc_bytes)) {
    (void)Send_Response(channel, FILE_RX_TX_NACK);
    return -1;
  }
  if (FS_Write(file, transfer_buffer, length) != length) {
    (void)Send_Response(channel, FILE_RX_TX_NACK);
    return 0;
  }
  if (!Send_Response(channel, FILE_RX_TX_ACK)) return 0;
  return 1;
}

static void Receive_File_Data(uart_channel_t channel, struct fs_file *file,
                              uint32_t file_size, uint16_t chunk_size) {
  uint32_t remaining = file_size;
  while (remaining > 0) {
    uint16_t length = remaining > chunk_size ? chunk_size : (uint16_t)remaining;
    int result;
    do {
      result = Receive_And_Write_Chunk(channel, file, length);
    } while (result == -1);

    if (result != 1) {
      FS_Close(file);
      return;
    }
    remaining -= length;
  }
  (void)FS_Sync(file);
  FS_Close(file);
}

static void File_Receive(uart_channel_t channel) {
  struct fs_file *file = Receive_And_Open_File(channel);
  if (file == 0) return;

  uint32_t file_size = Receive_Valid_File_Size(channel);
  if (file_size == 0) {
    FS_Close(file);
    return;
  }

  if (!Send_Chunk_Size(channel)) {
    FS_Close(file);
    return;
  }
  Receive_File_Data(channel, file, file_size, FILE_RX_TX_BUFFER_SIZE);
}

static struct fs_file *Open_File_To_Send(const char *filename,
                                         size_t *filename_length,
                                         uint32_t *file_size) {
  if (filename == 0) return 0;

  uint16_t length = strnlen(filename, FILENAME_SIZE_BUFFER - 1);
  if (length == 0 || filename[length] != '\0' ||
      !Is_Valid_Filename((const uint8_t *)filename, (uint8_t)length)) {
    return 0;
  }

  struct fs_file *file = FS_Open(filename, FS_O_READ);
  if (file == 0) return 0;

  off_t size = FS_File_Size(file);
  if (size <= 0 || (uint64_t)size > UINT32_MAX) {
    FS_Close(file);
    return 0;
  }

  *filename_length = length;
  *file_size = (uint32_t)size;
  return file;
}

static int Send_File_Metadata(uart_channel_t channel, const char *filename,
                              size_t filename_length, uint32_t file_size) {
  uint8_t size_bytes[sizeof(uint32_t)];
  uint8_t response;

  if (!Send_Response(channel, FILE_TRANSMIT_BEGIN_BYTE) ||
      !Receive_Exact(channel, &response, sizeof(response)) ||
      response != FILE_RX_TX_ACK ||
      !Send_Response(channel, (uint8_t)filename_length) ||
      !Receive_Exact(channel, &response, sizeof(response)) ||
      response != FILE_RX_TX_ACK ||
      !Send_Exact(channel, (const uint8_t *)filename,
                  (uint16_t)filename_length) ||
      !Receive_Exact(channel, &response, sizeof(response)) ||
      response != FILE_RX_TX_ACK) {
    return 0;
  }

  Write_U32_LE(size_bytes, file_size);
  if (!Send_Exact(channel, size_bytes, sizeof(size_bytes)) ||
      !Receive_Exact(channel, &response, sizeof(response)) ||
      response != FILE_RX_TX_ACK) {
    return 0;
  }
  return 1;
}

static uint16_t Negotiate_Chunk_Size(uart_channel_t channel) {
  uint8_t size_bytes[2];
  if (!Receive_Exact(channel, size_bytes, sizeof(size_bytes))) return 0;

  uint16_t chunk_size =
      (uint16_t)size_bytes[0] | ((uint16_t)size_bytes[1] << 8);
  if (chunk_size == 0 || chunk_size > FILE_RX_TX_BUFFER_SIZE) {
    (void)Send_Response(channel, FILE_RX_TX_NACK);
    return 0;
  }
  if (!Send_Response(channel, FILE_RX_TX_ACK)) return 0;
  return chunk_size;
}

static int Send_One_Chunk(uart_channel_t channel, struct fs_file *file,
                          uint32_t remaining, uint16_t chunk_size,
                          uint32_t *sent) {
  uint16_t length = remaining > chunk_size ? chunk_size : (uint16_t)remaining;
  if (FS_Read(file, transfer_buffer, length) != length) return 0;

  uint8_t crc_bytes[sizeof(uint32_t)];
  Write_U32_LE(crc_bytes, CRC32(transfer_buffer, length));

  while (1) {
    uint8_t response;
    if (!Send_Exact(channel, transfer_buffer, length) ||
        !Send_Exact(channel, crc_bytes, sizeof(crc_bytes)) ||
        !Receive_Exact(channel, &response, sizeof(response))) {
      return 0;
    }
    if (response == FILE_RX_TX_ACK) break;
    if (response != FILE_RX_TX_NACK) return 0;
  }

  *sent += length;
  return 1;
}

static int Send_File_Data(uart_channel_t channel, struct fs_file *file,
                          uint32_t file_size, uint16_t chunk_size) {
  uint32_t sent = 0;
  while (sent < file_size) {
    if (!Send_One_Chunk(channel, file, file_size - sent, chunk_size, &sent))
      return 0;
  }
  return 1;
}

eos_err_code_t File_Send_On_Channel(uart_channel_t channel,
                                    const char *filename) {
  size_t filename_length;
  uint32_t file_size;
  struct fs_file *file =
      Open_File_To_Send(filename, &filename_length, &file_size);
  if (file == 0) return EOS_ERR_NO_ENTRY;

  if (!Send_File_Metadata(channel, filename, filename_length, file_size)) {
    FS_Close(file);
    return EOS_ERR_IO;
  }

  uint16_t chunk_size = Negotiate_Chunk_Size(channel);
  if (chunk_size == 0) {
    FS_Close(file);
    return EOS_ERR_TIMEOUT;
  }

  int sent = Send_File_Data(channel, file, file_size, chunk_size);
  FS_Close(file);
  return sent ? EOS_ERR_OK : EOS_ERR_IO;
}

eos_err_code_t File_Send(const char *filename) {
  return File_Send_On_Channel(UART_CHANNEL_FILE, filename);
}

static int Receive_Request_Length(uart_channel_t channel) {
  uint8_t filename_length;
  if (!Receive_Filename_Length(channel, &filename_length)) return 0;
  if (!Receive_Filename(channel, filename_length)) return 0;
  return filename_length;
}

static struct fs_file *Open_Requested_File(uart_channel_t channel) {
  struct fs_file *file = FS_Open((const char *)transfer_filename, FS_O_READ);
  if (file == 0) {
    (void)Send_Response(channel, FILE_RX_TX_NACK);
    return 0;
  }
  if (!Send_Response(channel, FILE_RX_TX_ACK)) {
    FS_Close(file);
    return 0;
  }
  return file;
}

static int Send_Requested_File_Size(uart_channel_t channel,
                                    struct fs_file *file) {
  off_t size = FS_File_Size(file);
  if (size <= 0 || (uint64_t)size > UINT32_MAX) {
    (void)Send_Response(channel, FILE_RX_TX_NACK);
    return 0;
  }

  uint8_t size_bytes[sizeof(uint32_t)];
  Write_U32_LE(size_bytes, (uint32_t)size);
  uint8_t response;
  if (!Send_Exact(channel, size_bytes, sizeof(size_bytes)) ||
      !Receive_Exact(channel, &response, sizeof(response)) ||
      response != FILE_RX_TX_ACK) {
    return 0;
  }
  return 1;
}

static void File_Transmit_Request(uart_channel_t channel) {
  int filename_length = Receive_Request_Length(channel);
  if (filename_length <= 0) return;

  struct fs_file *file = Open_Requested_File(channel);
  if (file == 0) return;

  if (!Send_Requested_File_Size(channel, file)) {
    FS_Close(file);
    return;
  }

  uint16_t chunk_size = Negotiate_Chunk_Size(channel);
  if (chunk_size == 0) {
    FS_Close(file);
    return;
  }

  off_t size = FS_File_Size(file);
  if (size <= 0) {
    FS_Close(file);
    return;
  }
  (void)Send_File_Data(channel, file, (uint32_t)size, chunk_size);
  FS_Close(file);
}

static void File_RX_TX_Task(void *param) {
  (void)param;
  const uart_channel_t channel = UART_CHANNEL_FILE;
  uint8_t byte;

  while (1) {
    if (!Receive_Exact(channel, &byte, sizeof(byte))) {
      pPend_Task_Switch();
      continue;
    }

    if (byte == FILE_TRANSMIT_BEGIN_BYTE) {
      // Receiving a file
      if (!Send_Response(channel, FILE_RX_TX_ACK)) continue;
      File_Receive(channel);
    } else if (byte == FILE_RECEIVE_BEGIN_BYTE) {
      // Transmitting a file
      if (!Send_Response(channel, FILE_RX_TX_ACK)) continue;
      File_Transmit_Request(channel);
    }
  }
}

void File_RX_TX_Init(void) {
  CRC32_Init_Table();
  kassert(Task_Create("File_RX_TX", File_RX_TX_Task, 0, T_KERNEL) != 0);
}
