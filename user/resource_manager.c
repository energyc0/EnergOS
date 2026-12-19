#include "portable/resource_manager.h"

#include <stdint.h>

#include "kernel/syscall_defs.h"
#include "portable/syscall.h"
#include "user/syscall.h"

rm_handle_t RM_Acquire(rm_resource_id_t id, uint32_t access) {
  return (rm_handle_t)(int32_t)pSystem_Call_Arg2(SYSCALL_RM_ACQUIRE, id,
                                                 access);
}

eos_err_code_t RM_Release(rm_handle_t handle) {
  return (eos_err_code_t)(int32_t)pSystem_Call_Arg1(SYSCALL_RM_RELEASE,
                                                    (uint32_t)handle);
}

eos_err_code_t RM_GPIO_Configure(rm_handle_t handle, rm_gpio_mode_t mode,
                                 rm_gpio_pull_t pull, rm_gpio_speed_t speed) {
  return (eos_err_code_t)(int32_t)pSystem_Call_Arg4(
      SYSCALL_RM_GPIO_CONFIGURE, (uint32_t)handle, (uint32_t)mode,
      (uint32_t)pull, (uint32_t)speed);
}

static eos_err_code_t Result_From_Transfer(size_t transferred,
                                           size_t expected) {
  int32_t result = (int32_t)transferred;
  if (result < 0) return (eos_err_code_t)result;
  return transferred == expected ? EOS_ERR_OK : EOS_ERR_ERROR;
}

eos_err_code_t RM_GPIO_Write(rm_handle_t handle, uint32_t level) {
  if (level > 1u) return EOS_ERR_INVALID_ARGUMENT;

  uint8_t value = (uint8_t)level;
  size_t written = Write(handle, &value, sizeof(value));
  return Result_From_Transfer(written, sizeof(value));
}

int32_t RM_GPIO_Read(rm_handle_t handle) {
  uint8_t value = 0;
  size_t read = Read(handle, &value, sizeof(value));
  if ((int32_t)read < 0) return (int32_t)read;
  if (read != sizeof(value)) return EOS_ERR_ERROR;
  return value != 0u ? 1 : 0;
}
