#ifndef USER_TYPEDEFS_H
#define USER_TYPEDEFS_H

#include <stdint.h>

#include "task_privilege.h"

/* Task identifier. Assigned monotonically and never reused. */
typedef uint32_t tid_t;
typedef void (*task_entry_t)(void*);

typedef enum {
  LOAD_SLOT0 = 0,
  LOAD_SLOT1 = 1,
  LOAD_SLOT2 = 2,
  LOAD_SLOT3 = 3,
  LOAD_SLOT4 = 4,
  LOAD_SLOT_COUNT
} user_slot_t;

typedef enum energos_err_code {
  EOS_ERR_ERROR = -1,
  EOS_ERR_OK = 0,
  EOS_ERR_BUSY = -2,
  EOS_ERR_INVALID_ARGUMENT = -3,
  EOS_ERR_NO_ENTRY = -4,
  EOS_ERR_BAD_FD = -5,
  EOS_ERR_NO_MEM = -6,
  EOS_ERR_FAULT = -7,
  EOS_ERR_EXIST = -8,
  EOS_ERR_TIMEOUT = -9,
  EOS_ERR_IO = -10,
  EOS_ERR_NOT_PERMITTED = -11,
  EOS_ERR_BAD_HANDLE = -12
} eos_err_code_t;

/* Opaque storage for statically allocated mutexes. */
typedef struct mutex {
  uintptr_t _opaque[4];
} mutex_t;

/* Opaque storage for statically allocated semaphores. */
struct semaphore {
  uintptr_t _opaque[5];
};

typedef struct semaphore semaphore_counter_t;
typedef struct semaphore semaphore_binary_t;

#define MUTEX_INIT() {0}
#define SEMAPHORE_COUNTER_INIT(limit) \
  {{(uintptr_t)(limit), (uintptr_t)(limit), 0, 0, 0}}
#define SEMAPHORE_BINARY_INIT() SEMAPHORE_COUNTER_INIT(1)

typedef struct event {
  uintptr_t _opaque[3];
} event_t;

typedef struct list {
  void* value;
  struct list* next;
} list_t;

typedef uint32_t event_wait_bits_t;

typedef uint32_t event_flag_bits_t;

#define EVENT_FLAG_NONE ((event_flag_bits_t)0)
// Wait for all of the bits in the mask to be set,
// otherwise wait for any of the bits in the mask to be set
#define EVENT_FLAG_WAIT_ALL ((event_flag_bits_t)1 << 0)
// Wait for wake and clear wait flags on wake,
// otherwise wait for wake and do not clear wait flags on wake
#define EVENT_FLAG_CLEAR_WAKE ((event_flag_bits_t)1 << 1)

#define IS_EVENT_FLAG_WAIT_ANY(flags) (((flags) & EVENT_FLAG_WAIT_ALL) == 0)
#define IS_EVENT_FLAG_WAIT_ALL(flags) \
  (((flags) & EVENT_FLAG_WAIT_ALL) == EVENT_FLAG_WAIT_ALL)
#define IS_EVENT_FLAG_NCLEAR_WAKE(flags) \
  (((flags) & EVENT_FLAG_CLEAR_WAKE) == 0)
#define IS_EVENT_FLAG_CLEAR_WAKE(flags) \
  (((flags) & EVENT_FLAG_CLEAR_WAKE) == EVENT_FLAG_CLEAR_WAKE)

typedef uint32_t event_signal_flag_bits_t;

// Wake all tasks according to the bitmask,
// otherwise wake only one task according to the bitmask
#define EVENT_SIGNAL_FLAG_WAKE_ONE ((event_signal_flag_bits_t)1 << 0)
#define EVENT_SIGNAL_FLAG_NONE ((event_signal_flag_bits_t)0)

#define IS_EVENT_SIGNAL_FLAG_WAKE_ONE(flags) \
  (((flags) & EVENT_SIGNAL_FLAG_WAKE_ONE) == EVENT_SIGNAL_FLAG_WAKE_ONE)
#define IS_EVENT_SIGNAL_FLAG_WAKE_ALL(flags) \
  (((flags) & EVENT_SIGNAL_FLAG_WAKE_ONE) == 0)

typedef eos_err_code_t sync_result_t;

#define S_SUCCESS EOS_ERR_OK
#define S_BUSY EOS_ERR_BUSY
#define S_DEADTASK EOS_ERR_FAULT
#define S_NOT_OWNER EOS_ERR_NOT_PERMITTED
#define S_REENTER EOS_ERR_BUSY
#define S_INVALID_ARGUMENT EOS_ERR_INVALID_ARGUMENT

typedef uint32_t fs_open_flags;

#define FS_O_READ ((fs_open_flags)0x0001)   // Open a file as read only
#define FS_O_WRITE ((fs_open_flags)0x0002)  // Open a file as write only
#define FS_O_RDWR ((fs_open_flags)0x0003)   // Open a file as read and write
#define FS_O_CREAT \
  ((fs_open_flags)0x0100)                  // Create a file if it does not exist
#define FS_O_EXCL ((fs_open_flags)0x0200)  // Fail if a file already exists
#define FS_O_TRUNC \
  ((fs_open_flags)0x0400)  // Truncate the existing file to zero size
#define FS_O_APPEND \
  ((fs_open_flags)0x0800)  // Move to end of file on every write

enum seek_mode {
  FS_SEEK_SET,  // The file offset is set to offset bytes.
  FS_SEEK_CUR,  // The file offset is set to its current location plus offset
                // bytes.
  FS_SEEK_END,  // The file offset is set to the size of the file plus offset
                // bytes.
};

typedef int32_t off_t;

#define FD_STDIN 0
#define FD_STDOUT 1
#define FD_STDERR 2

// These fields need to be read after ENX_Loader_Task
typedef struct {
  eos_err_code_t error;
  task_entry_t entry;
  enum task_privilege image_privilege;
} enx_result_t;

#endif
