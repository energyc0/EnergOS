#include <stdint.h>
#include "apps/executer.h"
#include "apps/printer.h"
#include "kernel/sync.h"
#include "fs.h"
#include "file_rx_tx.h"
#include "kassert.h"
#include "task.h"
#include "uart.h"
#include "fd.h"
#include "string.h"
#include "uart_queue.h"
#include "reaper.h"
#include "apps/bad_task.h"
#include "apps/shell.h"
#include "user/syscall.h"
#include "user/typedefs.h"

/*
static const char task_message_1[] __attribute__((section(".user_rodata"))) =
    "p1\n";
static const char task_message_2[] __attribute__((section(".user_rodata"))) =
    "p2\n";

static const struct msg_and_time arg1
    __attribute__((section(".user_rodata"))) = {.msg = task_message_1,
                                                .sleep_time = 200};
static const struct msg_and_time arg2
    __attribute__((section(".user_rodata"))) = {.msg = task_message_2,
                                                .sleep_time = 400};
*/

static void DMA_Task(void *param) {
  (void)param;
  /*
  semaphore_binary_t sem = SEMAPHORE_BINARY_INIT();
  kassert(Kernel_Semaphore_Binary_Take(&sem) == S_SUCCESS);
  char msg[] = "Hello!\n\r";
  size_t msg_size = strlen(msg);
  pUART_Send_String(UART_CHANNEL_USER, (uint8_t *)"1\n\r");
  kassert(pUART_Send_DMA(UART_CHANNEL_USER, (uint8_t *)msg, msg_size, &sem) ==
          msg_size);
  kassert(Kernel_Semaphore_Binary_Take(&sem) == S_SUCCESS);
  pUART_Send_String(UART_CHANNEL_USER, (uint8_t *)"2\n\r");
  msg[0] = 'B';
  kassert(pUART_Send_DMA(UART_CHANNEL_USER, (uint8_t *)msg, msg_size, &sem) ==
          msg_size);
  kassert(Kernel_Semaphore_Binary_Take(&sem) == S_SUCCESS);
  pUART_Send_String(UART_CHANNEL_USER, (uint8_t *)"3\n\r");
  pUART_Send_String(UART_CHANNEL_USER, (const uint8_t *)"DMA complete\n\r");
  */
  /*
  struct fs_file *file = FS_Open("file.txt", FS_O_READ);
  kassert(file);
  off_t file_size = FS_Seek(file, 0, FS_SEEK_END);
  kassert(file_size > 0);
  char file_buf[file_size];
  pUART_Send_Int(UART_CHANNEL_USER, file_size);

  pUART_Send_String(UART_CHANNEL_USER, (uint8_t *)"\n\r");
  FS_Seek(file, 0, FS_SEEK_SET);
  int ret = FS_Read(file, file_buf, file_size);
  kassert(ret >= 0);
  pUART_Send_Int(UART_CHANNEL_USER, ret);
  pUART_Send_String(UART_CHANNEL_USER, (uint8_t *)"\n\r");

  pUART_Send(UART_CHANNEL_USER, (uint8_t *)file_buf, ret);
  FS_Close(file);
  return;
  */

  const size_t size = 128;
  char buf[size];
  while (1) {
    size_t received =
        pUART_Receive(UART_CHANNEL_USER, (uint8_t *)buf, sizeof(buf));

    if (received != 0) {
      semaphore_binary_t sem = SEMAPHORE_BINARY_INIT();
      pUART_Send_DMA(UART_CHANNEL_USER, (uint8_t *)buf, received, &sem);
      Kernel_Semaphore_Binary_Take(&sem);
    }
  }
}

void Task_Rec(void *param) {
  (void)param;
  pUART_Send_Int(UART_CHANNEL_USER, (int32_t)(param));
  pUART_Send_String(UART_CHANNEL_USER, (uint8_t *)"\n\r");
  if ((uint32_t)param == 1000) return;
  Task_Rec((void *)((int32_t)(param) + 1));
}

void Task_Exec2(void *param) {
  pUART_Send_String(UART_CHANNEL_USER, param);
  Execute("Printer", Printer, 0, T_USER);
  pUART_Send_String(UART_CHANNEL_USER, (uint8_t *)"Failed\n\r");
}

void Task_Exec1(void *param) {
  (void)param;
  pUART_Send_String(UART_CHANNEL_USER, (uint8_t *)"Task_Exec1\n\r");
  Execute("Task_Exec2", Task_Exec2, "Task_Exec2\n\r", T_KERNEL);
  pUART_Send_String(UART_CHANNEL_USER, (uint8_t *)"Failed\n\r");
}

void main() {
  // Task_Create("p1", Printer, (void *)&arg1, T_USER);
  // Task_Create("p2", Printer, (void *)&arg2, T_USER);
  //   Task_Create("bad_task", Bad_Task, 0, T_USER);
  // Task_Create("Shell", Shell_Start, 0, T_USER);
  kassert(FS_Init() == EOS_ERR_OK);
  File_RX_TX_Init();
  //  Task_Create("File_Opener", File_Opener, 0, T_USER);
  kassert(Task_Create("DMA_Task", DMA_Task, 0, T_KERNEL));
  // kassert(Task_Create("Bad_Stack_Task", Bad_Stack_Task, 0, T_USER));
  // kassert(Task_Create("Task_Rec", Task_Rec, (void *)(0), T_KERNEL));
  kassert(Task_Create("Task_Exec", Task_Exec1, 0, T_KERNEL));
  kassert(Task_Create("Executer", Executer_Task, 0, T_USER));
  Init_Fd_Table();
  Uart_Queue_Init();
  Reaper_Task_Init();
  Scheduler_Start();
}
