#ifndef STRING_H
#define STRING_H

#include <stddef.h>

size_t strlen(const char *str);
size_t strnlen(const char *str, size_t maxlen);
char *strcpy(char *destination, const char *source);
char *strchr(const char *str, int character);
int strcmp(const char *left, const char *right);
int strncmp(const char *left, const char *right, size_t count);
size_t strlcpy(char *destination, const char *source, size_t destination_size);

void *memcpy(void *dest, const void *src, size_t n);
void *memset(void *dest, int value, size_t n);
int memcmp(const void *left, const void *right, size_t size);
size_t strspn(const char *text, const char *characters);
size_t strcspn(const char *text, const char *characters);

#endif