#ifndef USER_SYSCALL_INTERNAL_H
#define USER_SYSCALL_INTERNAL_H

#include <stdint.h>

/*
    Internal syscall transport used by the shared user API implementation.

    The port provides these wrappers (for Cortex-M they execute the SVC
    instruction). They are implementation details of the shared user API and
    are not listed in user/api_exports.txt.
*/

uint32_t pSystem_Call(uint32_t sysnum);
uint32_t pSystem_Call_Arg1(uint32_t sysnum, uint32_t arg0);
uint32_t pSystem_Call_Arg2(uint32_t sysnum, uint32_t arg0, uint32_t arg1);
uint32_t pSystem_Call_Arg3(uint32_t sysnum, uint32_t arg0, uint32_t arg1,
                           uint32_t arg2);
uint32_t pSystem_Call_Arg4(uint32_t sysnum, uint32_t arg0, uint32_t arg1,
                           uint32_t arg2, uint32_t arg3);

#endif
