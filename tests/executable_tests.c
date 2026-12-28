#include "fs.h"
#include "kernel/executable.h"
#include "kernel/fd.h"
#include "kernel/resource_manager.h"
#include "kernel/syscall_defs.h"
#include "kernel/task.h"
#include "portable/scheduler.h"
#include "mpu.h"
#include "portable/syscall.h"
#include "portable/uart.h"
#include "test_port.h"
#include "test_support.h"
#include "user/syscall.h"
#include "util/crc32.h"
#include "util/string.h"

extern task_t *current_task;
extern void SVC_Handler_C(uint32_t *frame);
static struct {
  struct enx_header header;
  uint32_t payload[65];
} image;
static struct fs_file {
  size_t pos;
} file;
static unsigned erases, programs, closes;
static volatile unsigned runs;
static unsigned privileged_runs;
static int corrupt, program_error, close_error;
static tid_t original;
static unsigned releases;
static volatile unsigned observer_runs;
static unsigned last_flash_run;

static void Observer(void *param) {
  (void)param;
  for (;;) {
    ++observer_runs;
    pPend_Task_Switch();
  }
}

struct fs_file *FS_Open(const char *path, fs_open_flags flags) {
  TEST_CHECK(flags == FS_O_READ);
  file.pos = 0;
  return strcmp(path, "demo") == 0 ? &file : 0;
}

off_t FS_File_Size(struct fs_file *f) {
  TEST_CHECK(f == &file);
  return sizeof(image);
}

size_t FS_Read(struct fs_file *f, void *dst, size_t n) {
  if (n > 37) n = 37;  // Force short reads.
  TEST_CHECK(f->pos + n <= sizeof(image));
  for (size_t i = 0; i < n; ++i)
    ((uint8_t *)dst)[i] = ((const uint8_t *)&image)[f->pos + i];
  f->pos += n;
  return n;
}

off_t FS_Seek(struct fs_file *f, off_t pos, enum seek_mode mode) {
  TEST_CHECK(mode == FS_SEEK_SET && pos == sizeof(image.header));
  f->pos = pos;
  return pos;
}

eos_err_code_t FS_Close(struct fs_file *f) {
  TEST_CHECK(f == &file);
  closes++;
  return close_error ? EOS_ERR_IO : EOS_ERR_OK;
}

eos_err_code_t Flash_Erase_From_Ram(user_slot_t slot) {
  TEST_CHECK(slot == LOAD_SLOT0);
  TEST_CHECK(Get_Current_Task()->privilege == T_KERNEL);
  last_flash_run = observer_runs;
  erases++;
  for (size_t i = 0; i < sizeof(image.payload); ++i)
    ((uint8_t *)ENERGOS_USER0_FLASH_BASE)[i] = 0xff;
  return EOS_ERR_OK;
}

eos_err_code_t Flash_Program_From_Ram(user_slot_t slot, size_t offset,
                                      uint8_t *data, size_t size) {
  TEST_CHECK(slot == LOAD_SLOT0 && offset + size <= sizeof(image.payload));
  TEST_CHECK((offset == 0 && size == 256) || (offset == 256 && size == 4));
  TEST_CHECK(observer_runs != last_flash_run);
  last_flash_run = observer_runs;
  if (program_error) return EOS_ERR_TIMEOUT;
  programs++;
  if (corrupt) data[0] ^= 1;
  uint8_t *flash = (uint8_t *)ENERGOS_USER0_FLASH_BASE + offset;
  for (size_t i = 0; i < size; ++i) flash[i] &= data[i];
  return EOS_ERR_OK;
}

void Fd_Release_Task(tid_t tid) {
  if (tid == original) releases++;
}
void Reaper_Task_Enqueue(task_t *task) {
  (void)task;
  TEST_EXIT(3);
}
int Alloc_Fd(enum fd_type type, fd_entry_flags flags, void *ctx) {
  (void)type;
  (void)flags;
  (void)ctx;
  return -1;
}
size_t Read_Fd(int fd, void *buf, size_t len) {
  (void)fd;
  (void)buf;
  (void)len;
  return 0;
}
size_t Write_Fd(int fd, const void *buf, size_t len) {
  (void)fd;
  (void)buf;
  (void)len;
  return 0;
}
off_t Seek_Fd(int fd, off_t pos, enum seek_mode mode) {
  (void)fd;
  (void)pos;
  (void)mode;
  return -1;
}
eos_err_code_t Close_Fd(int fd) {
  (void)fd;
  return EOS_ERR_BAD_FD;
}
rm_handle_t Kernel_RM_Acquire(rm_resource_id_t id, uint32_t flags) {
  (void)id;
  (void)flags;
  return -1;
}
eos_err_code_t Kernel_RM_Release(rm_handle_t h) {
  (void)h;
  return EOS_ERR_BAD_HANDLE;
}
eos_err_code_t Kernel_RM_GPIO_Configure(rm_handle_t h, rm_gpio_mode_t mode,
                                        rm_gpio_pull_t pull,
                                        rm_gpio_speed_t speed) {
  (void)h;
  (void)mode;
  (void)pull;
  (void)speed;
  return EOS_ERR_BAD_HANDLE;
}

static void Set_Flags(enx_flags_t flags) {
  image.header.flags = flags;
  uint32_t crc = CRC32_Update(UINT32_MAX, (uint8_t *)&image.header,
                              offsetof(struct enx_header, crc32));
  image.header.crc32 =
      CRC32_Update(crc, (uint8_t *)image.payload, sizeof(image.payload)) ^
      UINT32_MAX;
}

static void Dispatch(test_svc_frame_t *frame) {
  // QEMU semihosting requires privileged mode.
  if (frame->r0 == SYSCALL_EXECUTE && Get_Current_Task()->privilege == T_USER)
    Set_Flags(ENX_FL_KERNEL);
  if (frame->r0 == SYSCALL_EXIT) {
    TEST_CHECK(Get_Current_Task()->privilege == T_USER);
    Set_Flags(0);
    if (++runs == 2) {
      TEST_CHECK(Get_Current_Tid() == original && releases == 1 &&
                 privileged_runs == 1);
      TEST_PASS("ENX spawn and replacement passed");
    }
    TEST_CHECK(Get_Current_Tid() != original);
  }
  SVC_Handler_C(&frame->r0);
}

static void App(void) {
  if (!(__get_CONTROL() & 1u)) {
    TEST_CHECK(Get_Current_Task()->privilege == T_KERNEL);
    privileged_runs++;
    return;
  }
  char name[] = "demo";
  TEST_CHECK(Execute(name, LOAD_SLOT0, EXECUTE_FLAG_REPLACE, 0) ==
             EOS_ERR_BUSY);
  TEST_CHECK(Execute(name, LOAD_SLOT1, 0, 0) == EOS_ERR_NOT_PERMITTED);
}

static void Caller(void *param) {
  (void)param;
  tid_t child = 0;
  TEST_CHECK(Execute((char *)1, LOAD_SLOT0, 0, &child) == EOS_ERR_FAULT);
  TEST_CHECK(Execute("missing", LOAD_SLOT0, 0, &child) == EOS_ERR_NO_ENTRY);
  TEST_CHECK(Execute("demo", LOAD_SLOT3, 0, &child) ==
             EOS_ERR_INVALID_ARGUMENT);
  image.header.text_entry++;
  TEST_CHECK(Execute("demo", LOAD_SLOT0, 0, &child) ==
             EOS_ERR_INVALID_ARGUMENT);
  image.header.text_entry--;
  image.header.text_size--;
  TEST_CHECK(Execute("demo", LOAD_SLOT0, 0, &child) ==
             EOS_ERR_INVALID_ARGUMENT);
  image.header.text_size++;
  image.header.data_size = 1;
  TEST_CHECK(Execute("demo", LOAD_SLOT0, 0, &child) ==
             EOS_ERR_INVALID_ARGUMENT);
  image.header.data_size = 0;
  image.header.crc32++;
  TEST_CHECK(Execute("demo", LOAD_SLOT0, 0, &child) == EOS_ERR_IO);
  image.header.crc32--;
  TEST_CHECK(!erases && !child && closes == 4);
  corrupt = 1;
  TEST_CHECK(Execute("demo", LOAD_SLOT0, 0, &child) == EOS_ERR_IO);
  corrupt = 0;
  TEST_CHECK(!child && erases == 1 && programs == 2);
  program_error = 1;
  TEST_CHECK(Execute("demo", LOAD_SLOT0, EXECUTE_FLAG_REPLACE, 0) ==
             EOS_ERR_TIMEOUT);
  program_error = 0;
  close_error = 1;
  TEST_CHECK(Execute("demo", LOAD_SLOT0, EXECUTE_FLAG_REPLACE, 0) ==
             EOS_ERR_IO);
  close_error = 0;
  TEST_CHECK(!releases && !runs && Get_Tid() == original);
  TEST_CHECK(Execute("demo", LOAD_SLOT0, 0, &child) == EOS_ERR_OK);
  TEST_CHECK(child && child != original && Wait(child) == EOS_ERR_OK);
  TEST_CHECK(runs == 1 && erases == 4);
  Set_Flags(ENX_FL_KERNEL);
  TEST_CHECK(Execute("demo", LOAD_SLOT0, 0, &child) == EOS_ERR_OK);
  TEST_CHECK(Wait(child) == EOS_ERR_OK && privileged_runs == 1);
  Set_Flags(0);
  Execute("demo", LOAD_SLOT0, EXECUTE_FLAG_REPLACE, 0);
  TEST_CHECK(0);
}

int main(void) {
  image.header = (struct enx_header){
      .magic_number = EXECUTABLE_MAGIC_NUMBER,
      .abi_version = ENX_ABI_VERSION,
      .text_entry = ENERGOS_USER0_FLASH_BASE,
      .text_size = sizeof(image.payload),
      .data_entry = ENERGOS_USER0_RAM_BASE,
      .stack_size = ENERGOS_USER0_RAM_SIZE - GUARD_REGION_SIZE,
      .image_size = sizeof(image),
  };
  // Thumb trampoline: ldr r0, [pc, #0]; bx r0.
  image.payload[0] = 0x47004800;
  image.payload[1] = (uint32_t)App;
  Set_Flags(0);
  // Harness code occupies a single RO region. The slot trampoline and
  // stack execute under the production per-task MPU mappings.
  Mpu_Set_Region(MPU_REGION_BOOT, 0x08000000u,
                 MPU_RASR_VALUE(MPU_RASR_SIZE_64KB, MPU_AP_PRIV_RO_URO, 0u));
  MPU->CTRL = MPU_CTRL_PRIVDEFENA_Msk | MPU_CTRL_ENABLE_Msk;
  __DSB();
  __ISB();
  original = Task_Create("caller", Caller, 0, T_KERNEL);
  TEST_CHECK(original);
  TEST_CHECK(Task_Create("observer", Observer, 0, T_KERNEL));
  current_task = Get_Task(original);
  current_task->state = T_RUNNING;
  Test_Port_Set_SVC_Handler(Dispatch);
  pSystem_Call(SYSCALL_JUMP_TASK);
  TEST_EXIT(1);
}
