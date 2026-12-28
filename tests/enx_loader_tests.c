#include "kernel/executable.h"
#include "kernel/fd.h"
#include "kernel/sync.h"
#include "portable/irq.h"
#include "portable/scheduler.h"
#include "test_support.h"
#include "util/crc32.h"

static struct {
  struct enx_header header;
  uint8_t payload[ENX_LOAD_BUFFER_SIZE + 4];
} image;

static task_t caller;
static user_slot_t test_slot;
static enx_result_t result;
static task_entry_t loader;
static void *pending;
static int defer;
static int mapped;
static const char name[] = "x";
static size_t position;
static size_t written;
static unsigned opens;
static unsigned closes;
static unsigned erases;
static unsigned programs;
static int critical;
static int open_result;
static off_t seek_result;
static eos_err_code_t program_error;
static eos_err_code_t close_error;

task_t *Get_Current_Task(void) { return &caller; }

task_entry_t pGet_Text_Entry(uintptr_t entry) {
  return (task_entry_t)(entry | 1u);
}

eos_err_code_t pFlash_Get_Regions(user_slot_t slot, mpu_regions_t *regions) {
  if ((unsigned)slot >= LOAD_SLOT_COUNT) return EOS_ERR_INVALID_ARGUMENT;
  *regions = (mpu_regions_t){.text = {0x08004000u + slot * 0x4000u, 0x4000u},
                             .data = {0x2001a000u + slot * 0x2000u, 0x2000u}};
  return EOS_ERR_OK;
}

mpu_config_t pMpu_Open_User_RAM(void) {
  TEST_CHECK(critical && !mapped);
  mapped = 1;
  return (mpu_config_t){.base = 123};
}

void pMpu_Close_User_RAM(mpu_config_t saved) {
  TEST_CHECK(critical && mapped && saved.base == 123);
  mapped = 0;
}

tid_t Task_Create_With_Region(const char *task_name, task_entry_t entry,
                              void *param, enum task_privilege privilege,
                              const region_t *text, const region_t *data,
                              const region_t *stack) {
  TEST_CHECK(task_name && entry && param && privilege == T_KERNEL);
  TEST_CHECK(text && text->base == RAMFUNC_KERNEL_BASE &&
             text->size == RAMFUNC_KERNEL_SIZE);
  TEST_CHECK(data && data->base == 0x08004000u + test_slot * 0x4000u &&
             data->size == 0x4000u && !stack);
  loader = entry;
  pending = param;
  return 7;
}

eos_err_code_t Task_Wait(tid_t tid) {
  TEST_CHECK(tid == 7 && !critical);
  if (defer) return EOS_ERR_BUSY;
  loader(pending);
  TEST_CHECK(!mapped && !critical);
  return EOS_ERR_OK;
}

static void Start(void) {
  TEST_CHECK(ENX_Start_Loading(name, test_slot, &result) == EOS_ERR_OK);
}

static mutex_t *last_mutex;
static sync_result_t lock_result;
static sync_result_t unlock_result;
static unsigned unlocks;

sync_result_t Kernel_Mutex_Try_Lock(mutex_t *mutex) {
  last_mutex = mutex;
  return lock_result;
}

sync_result_t Kernel_Mutex_Unlock(mutex_t *mutex) {
  TEST_CHECK(mutex == last_mutex);
  ++unlocks;
  return unlock_result;
}

static void Test_Slot_Metadata(void) {
  enx_slot_metadata_t metadata = {.flags = ENX_SLOT_FL_BUSY};
  TEST_CHECK(ENX_Get_Slot_Metadata(LOAD_SLOT_COUNT, &metadata) ==
             EOS_ERR_INVALID_ARGUMENT);
  TEST_CHECK(ENX_Get_Slot_Metadata((user_slot_t)-1, &metadata) ==
             EOS_ERR_INVALID_ARGUMENT);
  TEST_CHECK(ENX_Get_Slot_Metadata(LOAD_SLOT0, NULL) ==
             EOS_ERR_INVALID_ARGUMENT);
  TEST_CHECK(!last_mutex && !unlocks);

  lock_result = S_BUSY;
  TEST_CHECK(ENX_Get_Slot_Metadata(LOAD_SLOT0, &metadata) == EOS_ERR_BUSY);
  TEST_CHECK(metadata.flags == ENX_SLOT_FL_BUSY && !unlocks);
  mutex_t *first = last_mutex;

  lock_result = S_SUCCESS;
  unlock_result = S_NOT_OWNER;
  TEST_CHECK(ENX_Get_Slot_Metadata(LOAD_SLOT0, &metadata) == S_NOT_OWNER);
  TEST_CHECK(metadata.flags == ENX_SLOT_FL_BUSY && unlocks == 1);

  unlock_result = S_SUCCESS;
  TEST_CHECK(ENX_Get_Slot_Metadata(LOAD_SLOT0, &metadata) == EOS_ERR_OK);
  TEST_CHECK(!metadata.flags && !metadata.entry_address && unlocks == 2);

  lock_result = S_DEADTASK;
  metadata.flags = ENX_SLOT_FL_KERNEL;
  TEST_CHECK(ENX_Get_Slot_Metadata(LOAD_SLOT_COUNT - 1, &metadata) ==
             EOS_ERR_OK);
  TEST_CHECK(!metadata.flags && !metadata.entry_address && unlocks == 3);
  TEST_CHECK(last_mutex != first);
  lock_result = S_SUCCESS;
}

critical_state_t Enter_Critical(void) {
  TEST_CHECK(!critical);
  critical = 1;
  return 0;
}

void Exit_Critical(critical_state_t state) {
  TEST_CHECK(critical && state == 0);
  critical = 0;
}

int Open_Fd(const char *filename, fs_open_flags flags) {
  TEST_CHECK(filename != name && filename[0] == name[0] && !filename[1] &&
             flags == FS_O_READ);
  ++opens;
  return open_result;
}

eos_err_code_t Close_Fd(int fd) {
  TEST_CHECK(fd == 3 && !critical);
  ++closes;
  return close_error;
}

enum fd_type Get_Type_Fd(int fd) {
  TEST_CHECK(fd == 3);
  return FD_TYPE_FILE;
}

size_t Size_Fd(int fd) {
  TEST_CHECK(fd == 3);
  return sizeof(image);
}

size_t Read_Fd(int fd, void *buf, size_t len) {
  TEST_CHECK(fd == 3 && !critical);
  TEST_CHECK(len <= sizeof(image) - position);
  // Force Read_Exact to handle partial reads in both passes.
  if (len > 17) len = 17;
  for (size_t i = 0; i < len; ++i)
    ((uint8_t *)buf)[i] = ((uint8_t *)&image)[position++];
  return len;
}

off_t Seek_Fd(int fd, off_t offset, enum seek_mode whence) {
  TEST_CHECK(fd == 3 && whence == FS_SEEK_SET && !critical);
  TEST_CHECK(position == sizeof(image) && erases == 0);
  TEST_CHECK(offset == (off_t)sizeof(image.header));
  if (seek_result == offset) position = offset;
  return seek_result;
}

eos_err_code_t Flash_Erase_From_Ram(user_slot_t slot) {
  TEST_CHECK(critical && slot == test_slot);
  TEST_CHECK(position == sizeof(image.header) && !erases);
  ++erases;
  return EOS_ERR_OK;
}

eos_err_code_t Flash_Program_From_Ram(user_slot_t slot, size_t offset,
                                      uint8_t *data, size_t size) {
  TEST_CHECK(critical && slot == test_slot && erases == 1);
  TEST_CHECK(offset == written && size <= sizeof(image.payload) - offset);
  TEST_CHECK(size == (programs ? 4u : ENX_LOAD_BUFFER_SIZE));
  for (size_t i = 0; i < size; ++i)
    TEST_CHECK(data[i] == image.payload[offset + i]);
  ++programs;
  if (program_error) return program_error;
  written += size;
  return EOS_ERR_OK;
}

static void Prepare(void) {
  position = written = opens = closes = erases = programs = 0;
  open_result = 3;
  seek_result = sizeof(image.header);
  program_error = close_error = EOS_ERR_OK;
  test_slot = LOAD_SLOT0;
  caller.privilege = T_USER;
  result.entry = NULL;
  result.error = EOS_ERR_ERROR;
  image.header.magic_number = EXECUTABLE_MAGIC_NUMBER;
  image.header.flags = 0;
  image.header.image_size = sizeof(image);
  image.header.text_start = 0x08004000u;
  image.header.text_size = ENX_LOAD_BUFFER_SIZE;
  image.header.data_start = 0x2001a000u;
  image.header.stack_size = 0x1e00u;
  image.header.data_size = 4;
  for (size_t i = 0; i < sizeof(image.payload); ++i)
    image.payload[i] = (uint8_t)(i + 1);
}

static void Load(eos_err_code_t expected, unsigned expected_erases) {
  uint32_t crc = CRC32_Update(UINT32_MAX, (uint8_t *)&image.header,
                              offsetof(struct enx_header, crc32));
  image.header.crc32 =
      CRC32_Update(crc, image.payload, sizeof(image.payload)) ^ UINT32_MAX;
  Start();
  TEST_CHECK(result.error == expected && !critical);
  TEST_CHECK(opens == 1 && closes == (unsigned)(open_result >= 0));
  TEST_CHECK(erases == expected_erases);
  if (expected == EOS_ERR_OK) {
    TEST_CHECK((uintptr_t)result.entry == (image.header.text_start | 1u));
    TEST_CHECK(programs == 2 && written == sizeof(image.payload));
  } else {
    TEST_CHECK(result.entry == NULL);
  }
}

static void Test_Slot_Publication(void) {
  enx_slot_metadata_t metadata;
  Prepare();
  lock_result = S_BUSY;
  unsigned before = unlocks;
  Start();
  TEST_CHECK(result.error == EOS_ERR_BUSY && unlocks == before);
  TEST_CHECK(!opens && !erases && !programs);

  lock_result = S_SUCCESS;
  Load(EOS_ERR_OK, 1);
  TEST_CHECK(result.image_privilege == T_USER);
  TEST_CHECK(ENX_Get_Slot_Metadata(LOAD_SLOT0, &metadata) == EOS_ERR_OK);
  TEST_CHECK(metadata.flags == ENX_SLOT_FL_BUSY);
  TEST_CHECK(metadata.entry_address == result.entry);
  TEST_CHECK(metadata.regions.stack.base == 0x2001a200u);
  TEST_CHECK(metadata.regions.stack.size == 0x1e00u);

  Prepare();
  Start();
  TEST_CHECK(result.error == EOS_ERR_BUSY);
  TEST_CHECK(!opens && !erases && !programs);

  Prepare();
  test_slot = LOAD_SLOT1;
  image.header.text_start = 0x08008000u;
  image.header.data_start = 0x2001c000u;
  caller.privilege = T_KERNEL;
  image.header.flags = ENX_FL_KERNEL;
  Load(EOS_ERR_OK, 1);
  TEST_CHECK(result.image_privilege == T_KERNEL);

  Prepare();
  test_slot = LOAD_SLOT1;
  lock_result = S_DEADTASK;
  Start();
  TEST_CHECK(result.error == EOS_ERR_BUSY);
  TEST_CHECK(!opens && !erases && !programs);
  lock_result = S_SUCCESS;
  TEST_CHECK(ENX_Get_Slot_Metadata(LOAD_SLOT1, &metadata) == EOS_ERR_OK);
  TEST_CHECK(metadata.flags == (ENX_SLOT_FL_BUSY | ENX_SLOT_FL_KERNEL));
  TEST_CHECK((uintptr_t)metadata.entry_address == 0x08008001u);
}

static void Test_Request_Pool(void) {
  Prepare();
  enx_result_t first = {0}, second = {0};
  defer = 1;
  TEST_CHECK(ENX_Start_Loading(name, test_slot, &first) == EOS_ERR_BUSY);
  void *a = pending;
  TEST_CHECK(ENX_Start_Loading(name, test_slot, &second) == EOS_ERR_BUSY);
  void *b = pending;
  TEST_CHECK(a != b && !critical);
  TEST_CHECK(ENX_Start_Loading(name, test_slot, &result) == EOS_ERR_NO_MEM);
  lock_result = S_BUSY;
  loader(a);
  TEST_CHECK(first.error == EOS_ERR_BUSY && !second.error);
  defer = 0;
  Start();
  TEST_CHECK(result.error == EOS_ERR_BUSY && pending != b);
  loader(b);
  TEST_CHECK(second.error == EOS_ERR_BUSY && !critical && !mapped);
  lock_result = S_SUCCESS;
}

int main(void) {
  Test_Slot_Metadata();
  Test_Request_Pool();
  Prepare();
  image.header.data_start += 4;
  Load(EOS_ERR_INVALID_ARGUMENT, 0);
  Prepare();
  image.header.stack_size += GUARD_REGION_SIZE;
  Load(EOS_ERR_INVALID_ARGUMENT, 0);
  Prepare();
  image.header.flags = ENX_FL_KERNEL;
  Load(EOS_ERR_NOT_PERMITTED, 0);

  Prepare();
  image.header.image_size--;
  Load(EOS_ERR_INVALID_ARGUMENT, 0);

  Prepare();
  image.header.text_size = UINT32_MAX;
  Load(EOS_ERR_INVALID_ARGUMENT, 0);

  Prepare();
  image.header.text_size--;
  image.header.data_size++;
  Load(EOS_ERR_INVALID_ARGUMENT, 0);

  Prepare();
  image.header.crc32 = 0;
  Start();
  TEST_CHECK(result.error == EOS_ERR_INVALID_ARGUMENT);
  TEST_CHECK(position == sizeof(image) && !erases && closes == 1);

  Prepare();
  open_result = EOS_ERR_NO_ENTRY;
  Load(EOS_ERR_NO_ENTRY, 0);

  Prepare();
  seek_result = EOS_ERR_BAD_FD;
  Load(EOS_ERR_BAD_FD, 0);

  Prepare();
  seek_result = 0;
  Load(EOS_ERR_IO, 0);

  Prepare();
  program_error = EOS_ERR_TIMEOUT;
  close_error = EOS_ERR_IO;
  Load(EOS_ERR_TIMEOUT, 1);
  TEST_CHECK(programs == 1);

  Prepare();
  close_error = EOS_ERR_IO;
  Load(EOS_ERR_IO, 1);
  TEST_CHECK(written == sizeof(image.payload));

  Test_Slot_Publication();
  TEST_PASS("ENX loader tests passed");
}
