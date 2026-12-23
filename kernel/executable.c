#include "executable.h"
#include "flash.h"
#include "irq.h"
#include "kernel/fd.h"
#include <stddef.h>
#include <stdint.h>
#include "kernel_config.h"
#include "scheduler.h"
#include "user/syscall.h"
#include "user/typedefs.h"
#include "util/crc32.h"

typedef enum {
  ENX_LOAD_INIT,
  ENX_LOAD_VALIDATE,
  ENX_LOAD_ERASE,
  ENX_LOAD_READ,
  ENX_LOAD_PROGRAM,
  ENX_LOAD_DONE,
  ENX_LOAD_FAILED
} enx_load_state_t;

typedef struct {
  int fd;
  user_slot_t slot;

  struct enx_header header;

  size_t file_size;
  size_t progress;

  enx_load_state_t state;
  eos_err_code_t error;

  uint8_t buffer[ENX_LOAD_BUFFER_SIZE] __attribute__((aligned(4)));
} enx_loader_context_t;

RAMFUNC_KERNEL static eos_err_code_t Read_Exact(int fd, void *buffer,
                                                size_t size) {
  uint8_t *ptr = (uint8_t *)buffer;

  while (size > 0) {
    size_t read_size = Read_Fd(fd, ptr, size);

    if ((int)read_size <= 0) return EOS_ERR_FAULT;

    ptr += read_size;
    size -= read_size;
  }

  return EOS_ERR_OK;
}

static eos_err_code_t Check_CRC(int fd, const struct enx_header *header,
                                uint8_t *buffer, size_t size) {
  const size_t crc_offset = offsetof(struct enx_header, crc32);

  uint32_t crc = 0xFFFFFFFFU;

  crc = CRC32_Update(crc, (const uint8_t *)header, crc_offset);

  /*
   * crc32 is the last field of enx_header.
   * Therefore, continue directly with the file payload.
   */
  size_t remaining = header->image_size - sizeof(struct enx_header);

  while (remaining > 0) {
    size_t chunk = remaining;

    if (chunk > size) chunk = size;

    eos_err_code_t err = Read_Exact(fd, buffer, chunk);

    if (err != EOS_ERR_OK) return err;

    crc = CRC32_Update(crc, buffer, chunk);

    remaining -= chunk;
  }

  crc ^= 0xFFFFFFFFU;

  if (crc != header->crc32) return EOS_ERR_INVALID_ARGUMENT;

  return EOS_ERR_OK;
}

RAMFUNC_KERNEL static eos_err_code_t ENX_Is_Header_Valid(
    size_t file_size, struct enx_header *header) {
  /*
   * Validate header.
   */
  if (header->magic_number != EXECUTABLE_MAGIC_NUMBER)
    return EOS_ERR_INVALID_ARGUMENT;

  if ((header->flags & ENX_FL_MASK) != header->flags) return EOS_ERR_BAD_HANDLE;

  if (header->image_size !=
          header->data_size + header->text_size + sizeof(*header) ||
      header->image_size != file_size)
    return EOS_ERR_INVALID_ARGUMENT;

  return EOS_ERR_OK;
}

// Writes header data to the pointer, checks header validity and returns
// eos_err_code_t
RAMFUNC_KERNEL static eos_err_code_t ENX_Load_Valid_Header(
    int fd, struct enx_header *header) {
  if (fd < 0) return EOS_ERR_BAD_FD;

  if (Get_Type_Fd(fd) != FD_TYPE_FILE) return EOS_ERR_BAD_FD;

  size_t file_size = Size_Fd(fd);

  if (file_size < sizeof(*header)) return EOS_ERR_BAD_HANDLE;

  eos_err_code_t err = Read_Exact(fd, &header, sizeof(*header));

  if (err != EOS_ERR_OK) return err;

  return ENX_Is_Header_Valid(file_size, header);
}

RAMFUNC_KERNEL static void ENX_Loader_Task(void *arg) {
  enx_loader_context_t *ctx = arg;
  if (ctx == 0) return;

  while (ctx->state != ENX_LOAD_DONE && ctx->state != ENX_LOAD_FAILED) {
    switch (ctx->state) {
      case ENX_LOAD_INIT: {
        ctx->state = ENX_LOAD_VALIDATE;
        break;
      }
      case ENX_LOAD_VALIDATE: {
        if ((ctx->error = ENX_Load_Valid_Header(ctx->fd, &ctx->header)) !=
            EOS_ERR_OK)
          ctx->state = ENX_LOAD_FAILED;
        break;
      }
      case ENX_LOAD_ERASE: {
        critical_state_t state = Enter_Critical();
        if ((ctx->error = Flash_Erase_From_Ram(ctx->slot)) != EOS_ERR_OK)
          ctx->state = ENX_LOAD_FAILED;
        else
          ctx->state = ENX_LOAD_READ;
        Exit_Critical(state);
        break;
      }
      case ENX_LOAD_READ: {
        if ((ctx->error = Read_Exact(ctx->fd, ctx->buffer,
                                     sizeof(ctx->buffer))) != EOS_ERR_OK)
          ctx->state = ENX_LOAD_FAILED;
        else
          ctx->state = ENX_LOAD_PROGRAM;
        break;
      }
      case ENX_LOAD_PROGRAM: {
        critical_state_t state = Enter_Critical();
        if ((ctx->error = Flash_Program_From_Ram(
                 ctx->slot, ctx->progress, ctx->buffer, sizeof(ctx->buffer))) !=
            EOS_ERR_OK)
          ctx->state = ENX_LOAD_FAILED;
        else if ((ctx->progress += sizeof(ctx->buffer)) == ctx->file_size)
          ctx->state = ENX_LOAD_DONE;
        Exit_Critical(state);
        break;
      }
      default:
        ctx->state = ENX_LOAD_FAILED;
        break;
    }
  }
}

eos_err_code_t ENX_Load(int fd, user_slot_t slot) {
  struct enx_header header;
  eos_err_code_t err = ENX_Load_Valid_Header(fd, &header);
  if (err) return err;
  /*
   * Check CRC before modifying FLASH.
   */
  err = Check_CRC(fd, &header, file_size);

  if (err != EOS_ERR_OK) return err;

  /*
   * Skip header before reading .text + .rodata.
   */
  if (Seek_Fd(fd, sizeof(struct enx_header), FS_SEEK_SET) != 0)
    return EOS_ERR_FAULT;

  /*
   * CRC is valid. FLASH can now be modified.
   */

  err = Flash_Erase_From_Ram(slot);

  if (err != EOS_ERR_OK) return err;

  /*
   * Program .text + .rodata.
   */
  uint8_t buffer[ENX_LOAD_BUFFER_SIZE];

  size_t remaining = header.text_size;
  size_t offset = 0;

  while (remaining > 0) {
    size_t chunk = remaining;

    if (chunk > sizeof(buffer)) chunk = sizeof(buffer);

    err = Read_Exact(fd, buffer, chunk);

    if (err != EOS_ERR_OK) return err;

    err = Flash_Program_From_Ram(slot, offset, buffer, chunk);

    if (err != EOS_ERR_OK) return err;

    offset += chunk;
    remaining -= chunk;
  }

  return EOS_ERR_OK;
}

eos_err_code_t ENX_Load_Async(int fd, user_slot_t slot, tid_t *tid) {
  if (tid == NULL) {
    return EOS_ERR_INVALID_ARGUMENT;
  }

  tid_t loaded_tid = Task_Create("
}