#ifndef USER_SYSCALL_DEFS_H
#define USER_SYSCALL_DEFS_H

/*
    Syscall numbers shared by the kernel dispatcher and the public user API
    wrappers. These constants are compile-time ABI values and do not expose
    any kernel or platform state.
*/

#define SYSCALL_JUMP_TASK 0
#define SYSCALL_YIELD 1
#define SYSCALL_EXIT 2
#define SYSCALL_CREATE 3
#define SYSCALL_SLEEP 4
#define SYSCALL_WAKEUP 5
#define SYSCALL_MUTEX_LOCK 6
#define SYSCALL_MUTEX_UNLOCK 7
#define SYSCALL_MUTEX_TRY_LOCK 8
#define SYSCALL_PRINT_TASKS 9
#define SYSCALL_READ 10
#define SYSCALL_WAIT 11
#define SYSCALL_SEMAPHORE_TAKE 12
#define SYSCALL_SEMAPHORE_GIVE 13
#define SYSCALL_GET_TICK 14
#define SYSCALL_GET_TID 15
#define SYSCALL_WRITE 16
#define SYSCALL_OPEN 17
#define SYSCALL_CLOSE 18
#define SYSCALL_SEEK 19
#define SYSCALL_EVENT_WAIT 20
#define SYSCALL_EVENT_SIGNAL 21
#define SYSCALL_EVENT_CLEAR_BITS 22
#define SYSCALL_RM_ACQUIRE 23
#define SYSCALL_RM_RELEASE 24
#define SYSCALL_RM_GPIO_CONFIGURE 25
#define SYSCALL_EXECUTE_FILE 26
#define SYSCALL_EXECUTE 27

#define WAIT_RESULT_INVALID 0
#define WAIT_RESULT_PENDING 1
#define WAIT_RESULT_COMPLETE 2

#endif
