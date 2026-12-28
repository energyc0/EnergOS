#include "executable.h"
#include "flash.h"
#include "portable_config.h"
#include "uart.h"
#include "util.h"
#include "irq.h"
#include "kernel/fd.h"
#include "kernel/sync.h"
#include <stddef.h>
#include <stdint.h>
#include "kernel/task.h"
#include "kernel/typedefs.h"
#include "kernel_config.h"
#include "scheduler.h"
#include "string.h"
#include "user/syscall.h"
#include "user/task_privilege.h"
#include "user/typedefs.h"
#include "util/crc32.h"
#include "util/slab.h"

typedef enum {
  ENX_LOAD_INIT,
  ENX_LOAD_VALIDATE,
  ENX_LOAD_ERASE,
  ENX_LOAD_READ,
  ENX_LOAD_PROGRAM,
  ENX_LOAD_DONE,
  ENX_LOAD_FAILED
} enx_load_state_t;

typedef struct {
  int fd;
  user_slot_t slot;
  enum task_privilege privilege;

  struct enx_header header;

  size_t payload_size;
  size_t progress;

  enx_load_state_t state;
  eos_err_code_t error;

  size_t chunk_size;
  uint8_t buffer[ENX_LOAD_BUFFER_SIZE] __attribute__((aligned(4)));
} enx_loader_context_t;

typedef struct {
  mutex_t mutex;
  enx_slot_metadata_t metadata;
} enx_slot_t;

typedef struct {
  // These fields need to be initialized
  char filename[SYSCALL_MAX_STRING_SIZE];
  user_slot_t slot;
  enum task_privilege caller_privilege;

  // These fields need to be read after ENX_Start_Loading
  enx_result_t *result;
} enx_load_request_t;

static enx_slot_t slots[LOAD_SLOT_COUNT];

#define ENX_REQUEST_COUNT 2u

static enx_load_request_t requests[ENX_REQUEST_COUNT];
static slab_t request_slab;

enx_load_request_t *ENX_Get_Request(void) {
  critical_state_t state = Enter_Critical();
  if (!request_slab.capacity) {
    eos_err_code_t err = Slab_Init(&request_slab, requests, sizeof(requests),
                                   sizeof(requests[0]));
    if (err != EOS_ERR_OK) {
      Exit_Critical(state);
      return NULL;
    }
  }

  enx_load_request_t *request = Slab_Alloc(&request_slab);
  Exit_Critical(state);
  if (request) *request = (enx_load_request_t){0};
  return request;
}

void ENX_Free_Request(enx_load_request_t *request) {
  if (!request) return;

  critical_state_t state = Enter_Critical();
  Slab_Free(&request_slab, request);
  Exit_Critical(state);
}

static enx_slot_t *ENX_Get_Slot(user_slot_t slot) {
  if ((unsigned)slot >= LOAD_SLOT_COUNT) return NULL;
  return &slots[slot];
}

int Is_Entry_Address(uintptr_t addr, enx_slot_metadata_t *metadata) {
  if (metadata) *metadata = (enx_slot_metadata_t){0};
  if (!addr) return 0;

  for (unsigned i = 0; i < BUFLEN(slots); i++) {
    enx_slot_metadata_t snapshot;
    if (ENX_Get_Slot_Metadata((user_slot_t)i, &snapshot) != EOS_ERR_OK)
      continue;
    if (!(snapshot.flags & ENX_SLOT_FL_BUSY)) continue;
    if (addr != (uintptr_t)snapshot.entry_address) continue;

    if (metadata) *metadata = snapshot;
    return 1;
  }
  return 0;
}

eos_err_code_t ENX_Get_Slot_Metadata(user_slot_t slot,
                                     enx_slot_metadata_t *metadata) {
  enx_slot_t *s = ENX_Get_Slot(slot);
  if (!s || !metadata) return EOS_ERR_INVALID_ARGUMENT;

  sync_result_t result = Kernel_Mutex_Try_Lock(&s->mutex);
  if (result != S_SUCCESS && result != S_DEADTASK) return result;

  if (result == S_DEADTASK && !(s->metadata.flags & ENX_SLOT_FL_BUSY))
    s->metadata = (enx_slot_metadata_t){0};

  enx_slot_metadata_t snapshot = s->metadata;
  result = Kernel_Mutex_Unlock(&s->mutex);
  if (result != S_SUCCESS) return result;

  *metadata = snapshot;
  return EOS_ERR_OK;
}

RAMFUNC_KERNEL static eos_err_code_t Read_Exact(int fd, void *buffer,
                                                size_t size) {
  uint8_t *ptr = (uint8_t *)buffer;

  while (size > 0) {
    size_t read_size = Read_Fd(fd, ptr, size);

    if ((int)read_size <= 0) return EOS_ERR_FAULT;

    ptr += read_size;
    size -= read_size;
  }

  return EOS_ERR_OK;
}

static eos_err_code_t Check_CRC(int fd, const struct enx_header *header,
                                uint8_t *buffer, size_t size) {
  const size_t crc_offset = offsetof(struct enx_header, crc32);

  uint32_t crc = 0xFFFFFFFFU;

  crc = CRC32_Update(crc, (const uint8_t *)header, crc_offset);

  /*
   * crc32 is the last field of enx_header.
   * Therefore, continue directly with the file payload.
   */
  size_t remaining = header->image_size - sizeof(struct enx_header);

  while (remaining > 0) {
    size_t chunk = remaining;

    if (chunk > size) chunk = size;

    eos_err_code_t err = Read_Exact(fd, buffer, chunk);

    if (err != EOS_ERR_OK) return err;

    crc = CRC32_Update(crc, buffer, chunk);

    remaining -= chunk;
  }

  crc ^= 0xFFFFFFFFU;

  if (crc != header->crc32) return EOS_ERR_INVALID_ARGUMENT;

  return EOS_ERR_OK;
}

#ifdef USE_MPU
static eos_err_code_t ENX_Validate_Regions(const enx_loader_context_t *ctx,
                                           mpu_regions_t *regions) {
  eos_err_code_t err = pFlash_Get_Regions(ctx->slot, regions);
  if (err != EOS_ERR_OK) return err;

  const struct enx_header *header = &ctx->header;
  if (header->text_start != regions->text.base) return EOS_ERR_INVALID_ARGUMENT;
  if (header->data_start != regions->data.base) return EOS_ERR_INVALID_ARGUMENT;
  if (ctx->payload_size > regions->text.size) return EOS_ERR_INVALID_ARGUMENT;
  if (header->data_size > regions->data.size) return EOS_ERR_INVALID_ARGUMENT;
  if (header->bss_size > regions->data.size - header->data_size)
    return EOS_ERR_INVALID_ARGUMENT;

  size_t available = regions->data.size - header->data_size - header->bss_size;
  if (available < GUARD_REGION_SIZE) return EOS_ERR_INVALID_ARGUMENT;
  if (header->stack_size < LOADABLE_MIN_STACK_SIZE ||
      header->stack_size > available - GUARD_REGION_SIZE)
    return EOS_ERR_INVALID_ARGUMENT;
  if (header->stack_size % GUARD_REGION_SIZE != 0)
    return EOS_ERR_INVALID_ARGUMENT;

  uintptr_t bss_end = header->data_start + header->data_size + header->bss_size;

  uintptr_t guard_base =
      (bss_end + GUARD_REGION_SIZE - 1) & ~(GUARD_REGION_SIZE - 1);

  regions->stack.base = guard_base + GUARD_REGION_SIZE;
  regions->stack.size = header->stack_size;
  return EOS_ERR_OK;
}
#endif

RAMFUNC_KERNEL static eos_err_code_t ENX_Is_Header_Valid(
    enx_loader_context_t *ctx) {
  struct enx_header *header = &ctx->header;
  enum task_privilege callee_priv = ctx->privilege;
  /*
   * Validate header.
   */
  if (ctx->header.magic_number != EXECUTABLE_MAGIC_NUMBER)
    return EOS_ERR_INVALID_ARGUMENT;

  if ((header->flags & ENX_FL_MASK) != header->flags) return EOS_ERR_BAD_HANDLE;

  if (header->image_size != sizeof(*header) + ctx->payload_size)
    return EOS_ERR_INVALID_ARGUMENT;

  if (!header->text_size || header->text_size > ctx->payload_size)
    return EOS_ERR_INVALID_ARGUMENT;

  if (header->data_size != ctx->payload_size - header->text_size)
    return EOS_ERR_INVALID_ARGUMENT;

  if (header->text_size % sizeof(uint32_t) != 0)
    return EOS_ERR_INVALID_ARGUMENT;
  if (header->data_size % sizeof(uint32_t) != 0)
    return EOS_ERR_INVALID_ARGUMENT;

  if ((header->flags & ENX_FL_KERNEL) && callee_priv == T_USER)
    return EOS_ERR_NOT_PERMITTED;

  return Check_CRC(ctx->fd, header, ctx->buffer, sizeof(ctx->buffer));
}

RAMFUNC_KERNEL static eos_err_code_t ENX_Load_Header(
    enx_loader_context_t *ctx) {
  int fd = ctx->fd;
  if (fd < 0) return EOS_ERR_BAD_FD;

  if (Get_Type_Fd(fd) != FD_TYPE_FILE) return EOS_ERR_BAD_FD;

  size_t file_size = Size_Fd(fd);
  struct enx_header *header = &ctx->header;
  if ((int32_t)file_size < 0) return (eos_err_code_t)file_size;
  if (file_size < sizeof(*header)) return EOS_ERR_BAD_HANDLE;

  ctx->payload_size = file_size - sizeof(*header);
  return Read_Exact(fd, header, sizeof(*header));
}

RAMFUNC_KERNEL static eos_err_code_t ENX_Load(int fd, user_slot_t slot,
                                              enx_slot_metadata_t *metadata,
                                              enum task_privilege *privilege) {
  enx_loader_context_t context = {0};
  context.fd = fd;
  context.slot = slot;
  context.privilege = *privilege;
  context.state = ENX_LOAD_INIT;
  enx_loader_context_t *ctx = &context;

  while (ctx->state != ENX_LOAD_DONE && ctx->state != ENX_LOAD_FAILED) {
    switch (ctx->state) {
      case ENX_LOAD_INIT: {
        if ((ctx->error = ENX_Load_Header(ctx)) != EOS_ERR_OK) {
          ctx->state = ENX_LOAD_FAILED;
        } else {
          ctx->state = ENX_LOAD_VALIDATE;
        }
        break;
      }
      case ENX_LOAD_VALIDATE: {
#ifdef USE_MPU
        ctx->error = ENX_Validate_Regions(ctx, &metadata->regions);
        if (ctx->error != EOS_ERR_OK) {
          ctx->state = ENX_LOAD_FAILED;
          break;
        }
#endif
        if ((ctx->error = ENX_Is_Header_Valid(ctx)) != EOS_ERR_OK) {
          ctx->state = ENX_LOAD_FAILED;
        } else {
          ctx->privilege =
              ctx->header.flags & ENX_FL_KERNEL ? T_KERNEL : T_USER;
          off_t offset = sizeof(struct enx_header);
          off_t position = Seek_Fd(ctx->fd, offset, FS_SEEK_SET);
          if (position != offset) {
            ctx->error = position < 0 ? (eos_err_code_t)position : EOS_ERR_IO;
            ctx->state = ENX_LOAD_FAILED;
          } else {
            ctx->state = ENX_LOAD_ERASE;
          }
        }
        break;
      }
      case ENX_LOAD_ERASE: {
        critical_state_t state = Enter_Critical();
        if ((ctx->error = Flash_Erase_From_Ram(ctx->slot)) != EOS_ERR_OK)
          ctx->state = ENX_LOAD_FAILED;
        else
          ctx->state = ENX_LOAD_READ;
        Exit_Critical(state);
        break;
      }
      case ENX_LOAD_READ: {
        ctx->chunk_size = ctx->payload_size - ctx->progress;
        if (ctx->chunk_size > sizeof(ctx->buffer))
          ctx->chunk_size = sizeof(ctx->buffer);
        if ((ctx->error = Read_Exact(ctx->fd, ctx->buffer, ctx->chunk_size)) !=
            EOS_ERR_OK)
          ctx->state = ENX_LOAD_FAILED;
        else
          ctx->state = ENX_LOAD_PROGRAM;
        break;
      }
      case ENX_LOAD_PROGRAM: {
        critical_state_t state = Enter_Critical();
        if ((ctx->error = Flash_Program_From_Ram(
                 ctx->slot, ctx->progress, ctx->buffer, ctx->chunk_size)) !=
            EOS_ERR_OK)
          ctx->state = ENX_LOAD_FAILED;
        else if ((ctx->progress += ctx->chunk_size) == ctx->payload_size)
          ctx->state = ENX_LOAD_DONE;
        else
          ctx->state = ENX_LOAD_READ;
        Exit_Critical(state);
        break;
      }
      default:
        ctx->error = EOS_ERR_ERROR;
        ctx->state = ENX_LOAD_FAILED;
        break;
    }
  }

  if (ctx->state == ENX_LOAD_FAILED) return ctx->error;

  metadata->entry_address = pGet_Text_Entry(ctx->header.text_start);
#ifdef USE_MPU
  metadata->stack_size = ctx->header.stack_size;
#endif
  *privilege = ctx->privilege;
  return EOS_ERR_OK;
}

static void ENX_Publish_Result(enx_result_t *dst, const enx_result_t *src) {
  critical_state_t state = Enter_Critical();

#ifdef USE_MPU
  mpu_config_t saved = pMpu_Open_User_RAM();
#endif

  *dst = *src;

#ifdef USE_MPU
  pMpu_Close_User_RAM(saved);
#endif

  Exit_Critical(state);
}

void ENX_Loader_Task(void *arg) {
  enx_load_request_t *request = arg;
  if (!request) return;
  enx_result_t output = {0};

  user_slot_t slot = request->slot;
  enx_slot_t *s = ENX_Get_Slot(slot);
  if (!s) {
    output.error = EOS_ERR_INVALID_ARGUMENT;
    ENX_Publish_Result(request->result, &output);
    ENX_Free_Request(request);
    return;
  }

  sync_result_t result = Kernel_Mutex_Try_Lock(&s->mutex);
  if (result != S_SUCCESS && result != S_DEADTASK) {
    output.error = EOS_ERR_BUSY;
    ENX_Publish_Result(request->result, &output);
    ENX_Free_Request(request);
    return;
  }

  enx_slot_metadata_t metadata = {0};
  enum task_privilege privilege = request->caller_privilege;
  eos_err_code_t err = EOS_ERR_BUSY;
  if (!(s->metadata.flags & ENX_SLOT_FL_BUSY)) {
    if (result == S_DEADTASK) s->metadata = (enx_slot_metadata_t){0};

    int fd = Open_Fd(request->filename, FS_O_READ);
    if (fd < 0) {
      err = (eos_err_code_t)fd;
    } else {
      err = ENX_Load(fd, slot, &metadata, &privilege);
      eos_err_code_t close_err = Close_Fd(fd);
      if (err == EOS_ERR_OK) err = close_err;
    }
  }

  if (err == EOS_ERR_OK) {
    enx_slot_flags_t flags = ENX_SLOT_FL_BUSY;
    if (privilege == T_KERNEL) flags |= ENX_SLOT_FL_KERNEL;

    metadata.flags = flags;
    s->metadata = metadata;
    output.entry = metadata.entry_address;
    output.image_privilege = privilege;
  }

  result = Kernel_Mutex_Unlock(&s->mutex);
  if (err == EOS_ERR_OK) err = result;
  output.error = err;
  ENX_Publish_Result(request->result, &output);
  ENX_Free_Request(request);
}

eos_err_code_t ENX_Start_Loading(const char *filename, user_slot_t slot,
                                 enx_result_t *result) {
  if (!filename || !result) return EOS_ERR_INVALID_ARGUMENT;

#ifdef USE_MPU
  mpu_regions_t regions;
  eos_err_code_t err = pFlash_Get_Regions(slot, &regions);
  if (err != EOS_ERR_OK) return err;
#endif

  // Allocate using slab
  enx_load_request_t *req = ENX_Get_Request();
  if (req == 0) return EOS_ERR_NO_MEM;
  strlcpy(req->filename, filename, sizeof(req->filename));
  req->slot = slot;

  task_t *task = Get_Current_Task();
  if (!task) {
    ENX_Free_Request(req);
    return EOS_ERR_FAULT;
  }
  req->caller_privilege = task->privilege;

  req->result = result;

  // Task frees enx_load_request_t
#ifdef USE_MPU
  tid_t tid = Task_Create_With_Region(
      "ENX_Loader_Task", ENX_Loader_Task, req, T_KERNEL,
      &(const region_t){RAMFUNC_KERNEL_BASE, RAMFUNC_KERNEL_SIZE},
      &regions.text, NULL);
#else
  tid_t tid = Task_Create("ENX_Loader_Task", ENX_Loader_Task, req, T_KERNEL);
#endif
  if (!tid) {
    ENX_Free_Request(req);
    return EOS_ERR_NO_MEM;
  }
  return Task_Wait(tid);
}
