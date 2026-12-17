#include <stdint.h>

#include "user/io.h"
#include "user/syscall.h"

void File_Opener(void *param) {
  (void)param;
  int fd = Open("boot_count", FS_O_CREAT | FS_O_RDWR);
  if (fd < 0) {
    Write_Str("Failed to open boot_count file!\n");
    return;
  }

  uint32_t boot_count = 0;
  if (Seek(fd, 0, FS_SEEK_SET) < 0) {
    Write_Str("Failed to seek to start of the file!\n");
    if (Close(fd) != 0) Write_Str("Failed to close file descriptor!\n");
    return;
  }

  uint32_t bytes_read = Read(fd, &boot_count, sizeof(boot_count));
  if (bytes_read != 0 && bytes_read != sizeof(boot_count)) {
    Write_Str("Failed to read uint32_t from the file!\n");
    if (Close(fd) != 0) Write_Str("Failed to close file descriptor!\n");
    return;
  }

  boot_count += 1;
  if (Seek(fd, 0, FS_SEEK_SET) < 0) {
    Write_Str("Failed to seek to start of the file!\n");
    if (Close(fd) != 0) Write_Str("Failed to close file descriptor!\n");
    return;
  }
  uint32_t bytes_written = Write(fd, &boot_count, sizeof(boot_count));
  if (bytes_written != sizeof(boot_count)) {
    Write_Str("Failed to write uint32_t to the file!\n");
  }

  if (Close(fd) != 0) {
    Write_Str("Failed to close file descriptor!\n");
    return;
  }

  if (bytes_written == sizeof(boot_count)) {
    Write_Str("Boot count: ");
    Write_Int((int32_t)boot_count);
    Write_Char('\n');
  }
}
