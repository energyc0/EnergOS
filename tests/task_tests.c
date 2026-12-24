#include <stdint.h>

#include "kernel/sync.h"
#include "kernel/task.h"
#include "test_support.h"

extern task_t *current_task;
void Scheduler_Switch(void);

static void Entry(void *param) { (void)param; }

static uint32_t *last_stack;
static void (*last_entry)(void *param);
static void *last_param;
static task_t test_current_task;

uint32_t *pTask_Stack_Init(uint32_t *stack_top, void (*task_entry)(void *param),
                           void *param) {
  last_stack = stack_top;
  last_entry = task_entry;
  last_param = param;
  return stack_top;
}

// The tests exercise the scheduler, not the reaper.
void Reaper_Task_Init(void) {}
void Reaper_Task_Enqueue(task_t *task) { (void)task; }
void Fd_Release_Task(tid_t tid) { (void)tid; }

static void Test_Replace_Errors(void) {
  task_t *caller = current_task;
  tid_t tid = caller->tid;
  uint32_t *sp = caller->sp;
  TEST_CHECK(Task_Replace(0, Entry, 0, T_KERNEL) == EOS_ERR_INVALID_ARGUMENT);
  TEST_CHECK(Task_Replace("bad", 0, 0, T_KERNEL) == EOS_ERR_INVALID_ARGUMENT);
  TEST_CHECK(Task_Replace("bad", Entry, 0, (enum task_privilege)2) ==
             EOS_ERR_INVALID_ARGUMENT);
  caller->privilege = T_USER;
  TEST_CHECK(Task_Replace("bad", Entry, 0, T_KERNEL) == EOS_ERR_NOT_PERMITTED);
  caller->privilege = T_KERNEL;
  TEST_CHECK(current_task == caller && caller->tid == tid && caller->sp == sp);
  TEST_CHECK(caller->state == T_RUNNING);
}

int main(void) {
  int parameter = 42;
  test_current_task.state = T_RUNNING;
  current_task = &test_current_task;

  TEST_CHECK(Task_Create(0, Entry, &parameter, T_USER) == 0);
  TEST_CHECK(Task_Create("invalid", 0, &parameter, T_USER) == 0);
  TEST_CHECK(
      Task_Create("invalid", Entry, &parameter, (enum task_privilege)2) == 0);

  tid_t first_tid = Task_Create("first", Entry, &parameter, T_USER);
  uint32_t *first_stack = last_stack;
  TEST_CHECK(last_entry == Entry && last_param == &parameter);
  tid_t second_tid = Task_Create("second", Entry, 0, T_KERNEL);
  uint32_t *second_stack = last_stack;
  TEST_CHECK(last_entry == Entry && last_param == 0);
  tid_t third_tid = Task_Create("third", Entry, 0, T_USER);
  uint32_t *third_stack = last_stack;
  TEST_CHECK(first_tid != 0 && second_tid != 0 && third_tid != 0);
  TEST_CHECK(first_tid != second_tid && second_tid != third_tid);
  TEST_CHECK(first_stack != second_stack && first_stack != third_stack);

  task_t *first = Get_Task(first_tid);
  task_t *second = Get_Task(second_tid);
  task_t *third = Get_Task(third_tid);
  TEST_CHECK(first != 0 && second != 0 && third != 0);
  TEST_CHECK(first->state == T_READY && first->privilege == T_USER);
  TEST_CHECK(first->entry == Entry && first->name[0] == 'f');
  TEST_CHECK(second->sp == second_stack);
  TEST_CHECK(second->privilege == T_KERNEL);
  TEST_CHECK(first->sp == first_stack);
  TEST_CHECK(third->sp == third_stack);

  for (uint32_t i = 3; i < NTASKS; i++) {
    TEST_CHECK(Task_Create("extra", Entry, 0, T_USER) != 0);
  }
  TEST_CHECK(Task_Create("full", Entry, 0, T_USER) == 0);

  current_task = first;
  first->state = T_RUNNING;
  Task_Free(first);
  TEST_CHECK(first->state == T_UNUSED);
  TEST_CHECK(Task_Create("before-switch", Entry, 0, T_USER) == 0);
  Scheduler_Switch();
  TEST_CHECK(current_task != first);

  tid_t reused_tid = Task_Create("reused", Entry, 0, T_USER);
  TEST_CHECK(reused_tid != 0 && Get_Task(reused_tid) == first);

  Test_Replace_Errors();
  TEST_PASS("task tests passed");
}
