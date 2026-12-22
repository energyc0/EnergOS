#include "executable.h"
#include "flash.h"
#include "kernel/fd.h"
#include <stddef.h>
#include "kernel_config.h"
#include "user/syscall.h"
#include "user/typedefs.h"
#include "util/crc32.h"

static eos_err_code_t Read_Exact(int fd, void *buffer, size_t size) {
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
                                size_t file_size) {
  uint8_t buffer[ENX_LOAD_BUFFER_SIZE];

  const size_t crc_offset = offsetof(struct enx_header, crc32);

  uint32_t crc = 0xFFFFFFFFU;

  crc = CRC32_Update(crc, (const uint8_t *)header, crc_offset);

  /*
   * crc32 is the last field of enx_header.
   * Therefore, continue directly with the file payload.
   */
  size_t remaining = file_size - sizeof(struct enx_header);

  while (remaining > 0) {
    size_t chunk = remaining;

    if (chunk > sizeof(buffer)) chunk = sizeof(buffer);

    eos_err_code_t err = Read_Exact(fd, buffer, chunk);

    if (err != EOS_ERR_OK) return err;

    crc = CRC32_Update(crc, buffer, chunk);

    remaining -= chunk;
  }

  crc ^= 0xFFFFFFFFU;

  if (crc != header->crc32) return EOS_ERR_INVALID_ARGUMENT;

  return EOS_ERR_OK;
}

eos_err_code_t ENX_Load(int fd) {
  if (fd < 0) return EOS_ERR_BAD_FD;

  if (Get_Type_Fd(fd) != FD_TYPE_FILE) return EOS_ERR_BAD_FD;

  size_t file_size = Size_Fd(fd);

  if (file_size < sizeof(struct enx_header)) return EOS_ERR_INVALID_ARGUMENT;

  struct enx_header header;

  eos_err_code_t err = Read_Exact(fd, &header, sizeof(header));

  if (err != EOS_ERR_OK) return err;

  /*
   * Validate header.
   */
  if (header.magic_number != EXECUTABLE_MAGIC_NUMBER)
    return EOS_ERR_INVALID_ARGUMENT;

  if ((header.flags & ENX_FL_MASK) != header.flags) return EOS_ERR_BAD_HANDLE;

  if (header.image_size != file_size) return EOS_ERR_INVALID_ARGUMENT;

  if (header.image_size < sizeof(header)) return EOS_ERR_INVALID_ARGUMENT;

  size_t payload_size = header.image_size - sizeof(header);

  if (header.text_size > payload_size) return EOS_ERR_INVALID_ARGUMENT;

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
  user_slot_t slot = LOAD_SLOT0;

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