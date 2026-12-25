#include <stdint.h>

#include "fs.h"
#include "lfs_middleware.h"
#include "test_support.h"
#include "third_party/LittleFS/lfs.h"

#ifdef ENERGOS_DEVICE_TEST
#define BLOCK_SIZE 256u
#define BLOCK_COUNT 10u
#else
#define BLOCK_SIZE 512u
#define BLOCK_COUNT 32u
#endif

static int sync_error;
static uint8_t storage[BLOCK_COUNT][BLOCK_SIZE];
static uint32_t read_buffer[16];
static uint32_t prog_buffer[16];
static uint32_t lookahead_buffer[4];
static uint8_t free_space_test_data[BLOCK_SIZE * 3u];

static int Block_Read(const struct lfs_config *config, lfs_block_t block,
                      lfs_off_t offset, void *buffer, lfs_size_t size) {
  (void)config;
  if (block >= BLOCK_COUNT || offset > BLOCK_SIZE || size > BLOCK_SIZE - offset)
    return LFS_ERR_IO;
  const uint8_t *source = &storage[block][offset];
  uint8_t *destination = buffer;
  for (lfs_size_t i = 0; i < size; i++) destination[i] = source[i];
  return LFS_ERR_OK;
}

static int Block_Program(const struct lfs_config *config, lfs_block_t block,
                         lfs_off_t offset, const void *buffer,
                         lfs_size_t size) {
  (void)config;
  if (block >= BLOCK_COUNT || offset > BLOCK_SIZE ||
      size > BLOCK_SIZE - offset || offset % 16 != 0 || size % 16 != 0)
    return LFS_ERR_IO;
  const uint8_t *source = buffer;
  for (lfs_size_t i = 0; i < size; i++) {
    if ((uint8_t)(~storage[block][offset + i]) & source[i])
      return LFS_ERR_CORRUPT;
  }
  for (lfs_size_t i = 0; i < size; i++) storage[block][offset + i] &= source[i];
  return LFS_ERR_OK;
}

static int Block_Erase(const struct lfs_config *config, lfs_block_t block) {
  (void)config;
  if (block >= BLOCK_COUNT) return LFS_ERR_IO;
  for (lfs_size_t i = 0; i < BLOCK_SIZE; i++) storage[block][i] = 0xFF;
  return LFS_ERR_OK;
}

static int Block_Sync(const struct lfs_config *config) {
  (void)config;
  return sync_error;
}

eos_err_code_t LFS_Mid_Init(struct lfs_config *config) {
  if (config == 0) return EOS_ERR_INVALID_ARGUMENT;
  *config = (struct lfs_config){
      .read = Block_Read,
      .prog = Block_Program,
      .erase = Block_Erase,
      .sync = Block_Sync,
      .read_size = 16,
      .prog_size = 16,
      .block_size = BLOCK_SIZE,
      .block_count = BLOCK_COUNT,
      .cache_size = 64,
      .lookahead_size = 16,
      .block_cycles = 100,
      .read_buffer = read_buffer,
      .prog_buffer = prog_buffer,
      .lookahead_buffer = lookahead_buffer,
  };
  return EOS_ERR_OK;
}

static void Test_Create_Read_Seek(void) {
  const char contents[] = "persistent data";
  char readback[sizeof(contents)] = {0};
  struct fs_file *file = FS_Open("/log.bin", FS_O_CREAT | FS_O_RDWR);
  TEST_CHECK(file != 0);
  TEST_CHECK(FS_Read(file, 0, 1) == (uint32_t)EOS_ERR_INVALID_ARGUMENT);
  TEST_CHECK(FS_Write(file, 0, 1) == (uint32_t)EOS_ERR_INVALID_ARGUMENT);
  TEST_CHECK(FS_Read(file, 0, 0) == 0);
  TEST_CHECK(FS_Write(file, 0, 0) == 0);
  TEST_CHECK(FS_Write(file, contents, sizeof(contents)) == sizeof(contents));
  TEST_CHECK(FS_Sync(file) == 0);
  TEST_CHECK(FS_Seek(file, 0, FS_SEEK_SET) == 0);
  TEST_CHECK(FS_Read(file, readback, sizeof(readback)) == sizeof(readback));
  for (size_t i = 0; i < sizeof(contents); i++)
    TEST_CHECK(readback[i] == contents[i]);
  TEST_CHECK(FS_Read(file, readback, sizeof(readback)) == 0);
  TEST_CHECK(FS_Seek(file, 0, FS_SEEK_END) == (off_t)sizeof(contents));
  TEST_CHECK(FS_Seek(file, -4, FS_SEEK_CUR) == (off_t)sizeof(contents) - 4);
  TEST_CHECK(FS_Seek(file, -2, FS_SEEK_END) == (off_t)sizeof(contents) - 2);
  TEST_CHECK(FS_Seek(file, -1, FS_SEEK_SET) == (off_t)EOS_ERR_INVALID_ARGUMENT);
  TEST_CHECK(FS_Seek(file, 0, (enum seek_mode)99) ==
             (off_t)EOS_ERR_INVALID_ARGUMENT);
  TEST_CHECK(FS_Close(file) == 0);

  file = FS_Open("/log.bin", FS_O_READ);
  TEST_CHECK(file != 0);
  TEST_CHECK(FS_Write(file, contents, 1) == (uint32_t)EOS_ERR_BAD_FD);
  for (size_t i = 0; i < sizeof(readback); i++) readback[i] = 0;
  TEST_CHECK(FS_Read(file, readback, sizeof(readback)) == sizeof(readback));
  for (size_t i = 0; i < sizeof(contents); i++)
    TEST_CHECK(readback[i] == contents[i]);
  TEST_CHECK(FS_Close(file) == 0);
}

static void Test_Open_Flags_And_Limits(void) {
  struct fs_file *file;
  char buffer[8] = {0};
  const char append_data[] = "++";

  TEST_CHECK(FS_Open("/missing", FS_O_READ) == 0);
  TEST_CHECK(FS_Open("/log.bin", FS_O_CREAT | FS_O_EXCL | FS_O_WRITE) == 0);

  file = FS_Open("/log.bin", FS_O_WRITE | FS_O_APPEND);
  TEST_CHECK(file != 0);
  TEST_CHECK(FS_Write(file, append_data, sizeof(append_data)) ==
             sizeof(append_data));
  TEST_CHECK(FS_Close(file) == 0);

  file = FS_Open("/log.bin", FS_O_WRITE | FS_O_TRUNC);
  TEST_CHECK(file != 0);
  TEST_CHECK(FS_Sync(file) == 0);
  TEST_CHECK(FS_Close(file) == 0);

  file = FS_Open("/log.bin", FS_O_READ);
  TEST_CHECK(file != 0);
  TEST_CHECK(FS_Read(file, buffer, sizeof(buffer)) == 0);
  TEST_CHECK(FS_Close(file) == 0);

  file = FS_Open("/created", FS_O_CREAT | FS_O_WRITE);
  TEST_CHECK(file != 0);
  TEST_CHECK(FS_Read(file, buffer, sizeof(buffer)) == (uint32_t)EOS_ERR_BAD_FD);
  TEST_CHECK(FS_Close(file) == 0);

  // A failed final sync must still return the handle to the pool.
  file = FS_Open("/created", FS_O_WRITE);
  TEST_CHECK(file != 0);
  TEST_CHECK(FS_Write(file, append_data, sizeof(append_data)) ==
             sizeof(append_data));
  sync_error = LFS_ERR_IO;
  TEST_CHECK(FS_Close(file) == EOS_ERR_IO);
  sync_error = 0;

  struct fs_file *handles[FD_NUM];
  for (uint32_t i = 0; i < FD_NUM; i++) {
    handles[i] = FS_Open("/log.bin", FS_O_READ);
    TEST_CHECK(handles[i] != 0);
  }
  TEST_CHECK(FS_Open("/log.bin", FS_O_READ) == 0);
  for (uint32_t i = 0; i < FD_NUM; i++) TEST_CHECK(FS_Close(handles[i]) == 0);
}

static void Test_Free_Space(void) {
  uint32_t free_before;
  uint32_t free_after_write;
  uint32_t free_after_truncate;

  TEST_CHECK(FS_Get_Free_Space(0) == EOS_ERR_INVALID_ARGUMENT);
  TEST_CHECK(FS_Get_Free_Space(&free_before) == EOS_ERR_OK);

  for (uint32_t i = 0; i < sizeof(free_space_test_data); i++)
    free_space_test_data[i] = (uint8_t)i;

  struct fs_file *file =
      FS_Open("/space.bin", FS_O_CREAT | FS_O_TRUNC | FS_O_WRITE);
  TEST_CHECK(file != 0);
  TEST_CHECK(
      FS_Write(file, free_space_test_data, sizeof(free_space_test_data)) ==
      sizeof(free_space_test_data));
  TEST_CHECK(FS_Sync(file) == 0);
  TEST_CHECK(FS_Close(file) == 0);

  TEST_CHECK(FS_Get_Free_Space(&free_after_write) == 0);
  TEST_CHECK(free_after_write < free_before);

  file = FS_Open("/space.bin", FS_O_TRUNC | FS_O_WRITE);
  TEST_CHECK(file != 0);
  TEST_CHECK(FS_Sync(file) == 0);
  TEST_CHECK(FS_Close(file) == 0);

  TEST_CHECK(FS_Get_Free_Space(&free_after_truncate) == 0);
  TEST_CHECK(free_after_truncate > free_after_write);
}

int main(void) {
  for (uint32_t block = 0; block < BLOCK_COUNT; block++)
    for (uint32_t offset = 0; offset < BLOCK_SIZE; offset++)
      storage[block][offset] = 0xFF;

  TEST_CHECK(FS_Init() == 0);
  TEST_CHECK(FS_Open(0, FS_O_READ) == 0);
  TEST_CHECK(FS_Close(0) == EOS_ERR_INVALID_ARGUMENT);
  TEST_CHECK(FS_Read(0, 0, 0) == (uint32_t)EOS_ERR_INVALID_ARGUMENT);
  TEST_CHECK(FS_Read(0, storage[0], 1) == (uint32_t)EOS_ERR_INVALID_ARGUMENT);
  TEST_CHECK(FS_Write(0, 0, 0) == (uint32_t)EOS_ERR_INVALID_ARGUMENT);
  TEST_CHECK(FS_Write(0, storage[0], 1) == (uint32_t)EOS_ERR_INVALID_ARGUMENT);
  TEST_CHECK(FS_Sync(0) == EOS_ERR_INVALID_ARGUMENT);
  TEST_CHECK(FS_Seek(0, 0, FS_SEEK_SET) == (off_t)EOS_ERR_INVALID_ARGUMENT);

  Test_Free_Space();
  Test_Create_Read_Seek();
  Test_Open_Flags_And_Limits();
  TEST_PASS("filesystem tests passed");
}
