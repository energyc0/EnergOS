#include <stdint.h>

#include "kernel/fd.h"
#include "syscall.h"
#include "util/string.h"
#include "util/util.h"

static uint32_t Read_Char_Internal(char* c) {
  if (c == 0) return 0;
  while (!Read(FD_STDIN, c, 1)) Yield();
  return 1;
}

uint32_t Write_Str(const char* s) {
  if (s == 0) return 0;
  return Write(FD_STDOUT, s, strlen(s));
}

uint32_t Write_Int(int32_t n) {
  char buf[12];
  itoa(n, buf, sizeof(buf));
  return Write(FD_STDOUT, buf, strlen(buf));
}

uint32_t Write_Char(char c) { return Write(FD_STDOUT, &c, 1); }

uint32_t Read_Char(char* c) { return Read_Char_Internal(c); }

uint32_t Read_Str(char* buf, uint32_t size) {
  if (buf == 0 || size == 0) return -1;
  int ret = 0;
  uint32_t i = 0;
  for (; i < size - 1; i++) {
    ret = Read_Char_Internal(&buf[i]);
    if (ret != 0) break;
    if (ret == 0 || buf[i] == '\r' || buf[i] == '\n') break;
  }
  buf[i] = '\0';
  return ret;
}

uint32_t Read_Buf(uint8_t* buf, uint32_t size) {
  return Read(FD_STDIN, buf, size);
}

uint32_t Write_Hex(uint32_t v) {
  char buf[11];
  itox(v, buf, sizeof(buf));
  return Write(FD_STDOUT, buf, strlen(buf));
}
