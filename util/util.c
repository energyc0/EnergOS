#include "util.h"
#include "kernel/typedefs.h"
#include "string.h"

size_t strlen(const char *str) {
  const char *end = str;
  while (*end != '\0') {
    ++end;
  }
  return (size_t)(end - str);
}

size_t strnlen(const char *str, size_t maxlen) {
  const char *end = str;
  while (*end != '\0' && maxlen > 0) {
    ++end;
    --maxlen;
  }
  return (size_t)(end - str);
}

char *strcpy(char *destination, const char *source) {
  char *result = destination;
  while ((*destination++ = *source++) != '\0') {
  }
  return result;
}

char *strchr(const char *str, int character) {
  const unsigned char target = (unsigned char)character;
  while ((unsigned char)*str != target) {
    if (*str == '\0') {
      return NULL;
    }
    ++str;
  }
  return (char *)str;
}

int strcmp(const char *left, const char *right) {
  while (*left != '\0' && *left == *right) {
    ++left;
    ++right;
  }
  return (int)(unsigned char)*left - (int)(unsigned char)*right;
}

int strncmp(const char *left, const char *right, size_t count) {
  while (count > 0 && *left != '\0' && *left == *right) {
    ++left;
    ++right;
    --count;
  }
  if (count == 0) {
    return 0;
  }
  return (int)(unsigned char)*left - (int)(unsigned char)*right;
}

size_t strlcpy(char *destination, const char *source, size_t destination_size) {
  size_t len = strlen(source);

  if (destination_size > 0) {
    const size_t copy_size =
        len < destination_size - 1 ? len : destination_size - 1;
    for (size_t i = 0; i < copy_size; ++i) {
      destination[i] = source[i];
    }
    destination[copy_size] = '\0';
  }
  return len;
}

size_t itoa(int32_t value, char *destination, size_t destination_size) {
  char reversed[INT_BUFFER_SIZE];
  size_t digit_count = 0;
  uint32_t magnitude;

  if (value < 0) {
    magnitude = (uint32_t)(-(value + 1)) + 1u;
  } else {
    magnitude = (uint32_t)value;
  }

  do {
    reversed[digit_count++] = (char)('0' + magnitude % 10u);
    magnitude /= 10u;
  } while (magnitude != 0);

  const size_t result_length = digit_count + (value < 0 ? 1u : 0u);
  if (destination_size > 0) {
    size_t output_length = result_length;
    if (output_length >= destination_size) {
      output_length = destination_size - 1;
    }

    size_t output_index = 0;
    if (value < 0 && output_index < output_length) {
      destination[output_index++] = '-';
    }
    while (output_index < output_length) {
      destination[output_index] = reversed[digit_count - 1];
      --digit_count;
      ++output_index;
    }
    destination[output_index] = '\0';
  }
  return result_length;
}

size_t itox(uint32_t value, char *destination, size_t destination_size) {
  static const char digits[] = "0123456789ABCDEF";
  const size_t result_length = HEX_BUFFER_SIZE - 1;

  if (destination_size > 0) {
    size_t output_length = result_length;
    if (output_length >= destination_size) {
      output_length = destination_size - 1;
    }

    const char prefix[] = "0x";
    size_t output_index = 0;
    while (output_index < output_length && output_index < 2) {
      destination[output_index] = prefix[output_index];
      ++output_index;
    }
    while (output_index < output_length) {
      const size_t digit_index = output_index - 2;
      const unsigned int shift = (unsigned int)(28 - 4 * digit_index);
      destination[output_index] = digits[(value >> shift) & 0x0Fu];
      ++output_index;
    }
    destination[output_index] = '\0';
  }
  return result_length;
}

void *memcpy(void *dest, const void *src, size_t n) {
  for (size_t i = 0; i < n; i++) ((char *)dest)[i] = ((char *)src)[i];
  return dest;
}

void *memset(void *dest, int value, size_t n) {
  for (size_t i = 0; i < n; i++) ((char *)dest)[i] = value;
  return dest;
}

int memcmp(const void *left, const void *right, size_t size) {
  const unsigned char *a = left;
  const unsigned char *b = right;
  for (size_t i = 0; i < size; ++i) {
    if (a[i] != b[i]) {
      return a[i] < b[i] ? -1 : 1;
    }
  }
  return 0;
}

size_t strspn(const char *text, const char *characters) {
  size_t count = 0;
  while (text[count] != '\0') {
    const char *character = characters;
    while (*character != '\0' && *character != text[count]) {
      ++character;
    }
    if (*character == '\0') {
      break;
    }
    ++count;
  }
  return count;
}

size_t strcspn(const char *text, const char *characters) {
  size_t count = 0;
  while (text[count] != '\0') {
    const char *character = characters;
    while (*character != '\0' && *character != text[count]) {
      ++character;
    }
    if (*character != '\0') {
      break;
    }
    ++count;
  }
  return count;
}