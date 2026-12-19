#ifndef PORTABLE_RM_GPIO_H
#define PORTABLE_RM_GPIO_H

#include "portable/resource_manager.h"

/*
    Logical GPIO resource IDs exposed by the board.

    These IDs are not physical pin numbers. The platform resource table maps
    them to a concrete port and pin. Add a resource here only if user tasks are
    allowed to own it.
*/

#define RM_GPIO_RESOURCE_INVALID ((rm_resource_id_t)0u)
#define RM_GPIO_LED0 ((rm_resource_id_t)1u)

#endif
