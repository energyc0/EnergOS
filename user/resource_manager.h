#ifndef USER_RESOURCE_MANAGER_H
#define USER_RESOURCE_MANAGER_H

#include <stdint.h>

#include "user/typedefs.h"

/*
    Safe interface to board resources.

    User tasks never receive pointers to HAL structures or peripheral
    registers. They acquire a logical resource by its board-defined ID and use
    the returned handle through syscalls. Only resources explicitly exported
    by the board port can be acquired; kernel-owned pins stay private.
*/

/* Logical board resource ID. The mapping to a physical pin is platform code. */
typedef uint32_t rm_resource_id_t;

/*
    Handle returned by the kernel. It is a per-task file descriptor, so the
    generic Read/Write syscalls and Close work on it as well. Negative values
   are eos_err_code_t errors.
*/
typedef int32_t rm_handle_t;

#define RM_HANDLE_INVALID ((rm_handle_t)0)

typedef enum rm_resource_type {
  RM_RESOURCE_NONE = 0,
  RM_RESOURCE_GPIO_PIN = 1,
} rm_resource_type_t;

typedef enum rm_access {
  RM_ACCESS_NONE = 0,
  RM_ACCESS_READ = 1u << 0,
  RM_ACCESS_WRITE = 1u << 1,
  RM_ACCESS_READ_WRITE = RM_ACCESS_READ | RM_ACCESS_WRITE,
} rm_access_t;

typedef enum rm_gpio_mode {
  RM_GPIO_INPUT = 0,
  RM_GPIO_OUTPUT_PUSH_PULL,
  RM_GPIO_OUTPUT_OPEN_DRAIN,
} rm_gpio_mode_t;

typedef enum rm_gpio_pull {
  RM_GPIO_PULL_NONE = 0,
  RM_GPIO_PULL_UP,
  RM_GPIO_PULL_DOWN,
} rm_gpio_pull_t;

typedef enum rm_gpio_speed {
  RM_GPIO_SPEED_LOW = 0,
  RM_GPIO_SPEED_MEDIUM,
  RM_GPIO_SPEED_HIGH,
  RM_GPIO_SPEED_VERY_HIGH,
} rm_gpio_speed_t;

/*
    Logical GPIO resource IDs exposed by the board.

    These IDs are not physical pin numbers. The platform resource table maps
    them to a concrete port and pin. Add a resource here only if user tasks are
    allowed to own it.
*/

#define RM_GPIO_RESOURCE_INVALID ((rm_resource_id_t)0u)
#define RM_GPIO_LED0 ((rm_resource_id_t)1u)

/*
    Acquire exclusive ownership of a board resource.

    Returns a handle on success or a negative eos_err_code_t value:
      EOS_ERR_INVALID_ARGUMENT - invalid access mask
      EOS_ERR_NO_ENTRY         - the resource ID is not exported
      EOS_ERR_BUSY             - another task already owns the resource
      EOS_ERR_NO_MEM           - no free resource slots or descriptors
      EOS_ERR_FAULT            - no current task context
*/
rm_handle_t RM_Acquire(rm_resource_id_t id, uint32_t access);

/*
    Release a resource owned by the current task. This is equivalent to closing
    the handle with Close().
*/
eos_err_code_t RM_Release(rm_handle_t handle);

/*
    Configure a GPIO resource. Requires RM_ACCESS_WRITE because it changes the
    electrical state of the pin. Alternate-function modes are intentionally not
    exposed; peripheral pins are owned by their peripheral resources.
*/
eos_err_code_t RM_GPIO_Configure(rm_handle_t handle, rm_gpio_mode_t mode,
                                 rm_gpio_pull_t pull, rm_gpio_speed_t speed);

/*
    Write a digital level (0 or 1). Requires RM_ACCESS_WRITE and uses the
   regular SYSCALL_WRITE with a single-byte buffer.
*/
eos_err_code_t RM_GPIO_Write(rm_handle_t handle, uint32_t level);

/*
    Read a digital level. Returns 0/1 or a negative eos_err_code_t value. Uses
    the regular SYSCALL_READ with a single-byte buffer.
*/
int32_t RM_GPIO_Read(rm_handle_t handle);

#endif
