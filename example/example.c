#include "util/string.h"
#include "user/io.h"
#include "user/syscall.h"
#include "user/typedefs.h"

#define FILENAME "example.txt"
#define MESSAGE "Hello from file!\n"
#define BUFSIZE 128
static int buf[BUFSIZE];

void main(void) {
  Write_Str("Hello, World!\n");
  int fd = Open(FILENAME, FS_O_RDWR | FS_O_APPEND | FS_O_CREAT);
  if (fd < 0) {
    Write_Str("Failed to open " FILENAME "\n");
  }
  Write(fd, MESSAGE, strlen(MESSAGE));
  Close(fd);

  for (int i = 0; i < BUFSIZE; i++) {
    buf[i] = i;
    Write_Int(buf[i]);
  }
}