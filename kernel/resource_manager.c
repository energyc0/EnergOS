#include "kernel/resource_manager.h"

#include <stdint.h>

#include "kernel/fd.h"
#include "kernel/task.h"
#include "portable/irq.h"
#include "portable/kernel_config.h"
#include "portable/rm_gpio_port.h"

struct rm_owned_resource {
  rm_resource_id_t id;
  uint32_t used;
};

static struct rm_owned_resource resources[RM_MAX_RESOURCES];

rm_handle_t Kernel_RM_Acquire(rm_resource_id_t id, uint32_t access) {
  if (access == 0 ||
      (access & ~(uint32_t)(RM_ACCESS_READ | RM_ACCESS_WRITE)) != 0) {
    return EOS_ERR_INVALID_ARGUMENT;
  }
  if (!pRM_GPIO_Is_Valid(id)) return EOS_ERR_NO_ENTRY;

  tid_t owner_tid = Get_Current_Tid();
  if (owner_tid == 0) return EOS_ERR_FAULT;

  critical_state_t state = Enter_Critical();
  int free_slot = -1;
  for (uint32_t i = 0; i < RM_MAX_RESOURCES; i++) {
    if (resources[i].used && resources[i].id == id) {
      Exit_Critical(state);
      return EOS_ERR_BUSY;
    }
    if (!resources[i].used && free_slot < 0) free_slot = (int)i;
  }
  if (free_slot < 0) {
    Exit_Critical(state);
    return EOS_ERR_NO_MEM;
  }

  struct rm_owned_resource *resource = &resources[free_slot];
  resource->id = id;
  resource->used = 1;
  Exit_Critical(state);

  fd_entry_flags flags = 0;
  if ((access & RM_ACCESS_READ) != 0) flags |= FDFL_READABLE;
  if ((access & RM_ACCESS_WRITE) != 0) flags |= FDFL_WRITABLE;

  int fd = Alloc_Fd(FD_TYPE_RM_GPIO, flags, (void *)(uintptr_t)id);
  if (fd < 0) {
    state = Enter_Critical();
    resource->used = 0;
    resource->id = 0;
    Exit_Critical(state);
    return EOS_ERR_NO_MEM;
  }
  return (rm_handle_t)fd;
}

eos_err_code_t Kernel_RM_Release(rm_handle_t handle) {
  void *context;
  eos_err_code_t result = Get_Fd_Context(handle, FD_TYPE_RM_GPIO, 0, &context);
  if (result != EOS_ERR_OK) return result;
  (void)context;
  return Free_Fd(handle);
}

eos_err_code_t Kernel_RM_GPIO_Configure(rm_handle_t handle, rm_gpio_mode_t mode,
                                        rm_gpio_pull_t pull,
                                        rm_gpio_speed_t speed) {
  void *context;
  eos_err_code_t result =
      Get_Fd_Context(handle, FD_TYPE_RM_GPIO, FDFL_WRITABLE, &context);
  if (result != EOS_ERR_OK) return result;

  rm_resource_id_t id = (rm_resource_id_t)(uintptr_t)context;
  return pRM_GPIO_Configure(id, mode, pull, speed);
}

void Kernel_RM_Close_Resource(rm_resource_id_t id) {
  critical_state_t state = Enter_Critical();
  uint32_t found = 0;
  for (uint32_t i = 0; i < RM_MAX_RESOURCES; i++) {
    if (!resources[i].used || resources[i].id != id) continue;
    resources[i].used = 0;
    resources[i].id = 0;
    found = 1;
    break;
  }
  Exit_Critical(state);

  if (found) pRM_GPIO_Release(id);
}
