#include "executer.h"
#include "user/syscall.h"
#include "user/typedefs.h"
#include "user/io.h"

void Executer_Task(void* param) {
  (void)param;
  task_entry_t entry;
  eos_err_code_t err = Load_Task(FILENAME_ENX, LOAD_SLOT0, &entry);
  if (err != EOS_ERR_OK) {
    Write_Str("Failed to load task!\n");
    Write_Int(err);
    return;
  }

  Execute(FILENAME_ENX, entry, 0, T_USER);
  Write_Str("Failed to execute!\n");
}