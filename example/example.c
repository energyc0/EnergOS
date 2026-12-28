#include <stddef.h>
#include "util/util.h"
#include "util/string.h"
#include "user/io.h"
#include "user/syscall.h"
#include "user/typedefs.h"

#define FILENAME "example.txt"
#define MESSAGE "Hello from file!\n"
#define BUFSIZE 128
static int buf[BUFSIZE];

static int some_val = 0xDEADBEEF;

static void Write_Exact(const char* buf, size_t size) {
  size_t written = 0;
  while (written < size) {
    written += Write(FD_STDOUT, buf + written, size - written);
  }
}

void main(void) {
  Write_Str("Hello, World!\n");
  Write_Hex(some_val);
  Write_Str("\n");
  int fd = Open(FILENAME, FS_O_RDWR | FS_O_APPEND | FS_O_CREAT);
  if (fd < 0) {
    Write_Str("Failed to open " FILENAME "\n");
  }
  Write(fd, MESSAGE, strlen(MESSAGE));
  Close(fd);

  char str[16];
  for (int i = 0; i < BUFSIZE; i++) {
    buf[i] = i;
    size_t bytes = itoa(i, str, sizeof(str));
    str[bytes++] = '\n';
    str[bytes] = '\0';
    Write_Exact(str, bytes);
  }
}