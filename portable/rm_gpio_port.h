#ifndef PORTABLE_RM_GPIO_PORT_H
#define PORTABLE_RM_GPIO_PORT_H

#include "portable/resource_manager.h"

/*
    Internal platform interface for the resource manager.

    Implemented by each platform port. These functions are not part of the
    public SDK; user code must use the RM_* wrappers.
*/

int pRM_GPIO_Is_Valid(rm_resource_id_t id);

eos_err_code_t pRM_GPIO_Configure(rm_resource_id_t id, rm_gpio_mode_t mode,
                                  rm_gpio_pull_t pull, rm_gpio_speed_t speed);

eos_err_code_t pRM_GPIO_Write(rm_resource_id_t id, uint32_t level);

int32_t pRM_GPIO_Read(rm_resource_id_t id);

/* Restore the pin to its safe default state. */
eos_err_code_t pRM_GPIO_Release(rm_resource_id_t id);

#endif
