#include "executable.h"
#include "fs.h"
#include "kernel_config.h"

int ENX_Load(struct fs_file* file) {
  if (!file) return 0;

  size_t file_size = FS_File_Size(file);
  if (file_size < sizeof(struct enx_header)) return 0;

  struct enx_header header;
  if (FS_Read(file, &header, sizeof(struct enx_header)) !=
      sizeof(struct enx_header))
    return 0;

  if (header.magic_number != EXECUTABLE_MAGIC_NUMBER) return 0;
  char buf[header
  return 1;
}