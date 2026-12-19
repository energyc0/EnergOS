#ifndef KERNEL_RESOURCE_MANAGER_H
#define KERNEL_RESOURCE_MANAGER_H

#include "portable/resource_manager.h"

/* Kernel-side implementation of the resource syscalls. */
rm_handle_t Kernel_RM_Acquire(rm_resource_id_t id, uint32_t access);
eos_err_code_t Kernel_RM_Release(rm_handle_t handle);
eos_err_code_t Kernel_RM_GPIO_Configure(rm_handle_t handle, rm_gpio_mode_t mode,
                                        rm_gpio_pull_t pull,
                                        rm_gpio_speed_t speed);

/* Release ownership and restore the pin to its safe state. */
void Kernel_RM_Close_Resource(rm_resource_id_t id);

#endif
