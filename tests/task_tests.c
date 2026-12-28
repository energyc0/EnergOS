#include <stdint.h>

#include "kernel/executable.h"
#include "kernel/sync.h"
#include "kernel/task.h"
#include "test_support.h"

// These scheduler tests only replace tasks with built-in entries.
int Is_Entry_Address(uintptr_t addr, enx_slot_metadata_t *metadata) {
  (void)addr;
  if (metadata) *metadata = (enx_slot_metadata_t){0};
  return 0;
}

extern task_t *current_task;
void Scheduler_Switch(void);

static void Entry(void *param) { (void)param; }

static uintptr_t last_stack;
static task_entry_t last_entry;
static void *last_param;
static task_t test_current_task;

uintptr_t pTask_Stack_Init(uintptr_t stack_top, task_entry_t task_entry,
                           void *param, enum task_privilege privilege,
                           const mpu_config_t *data) {
  TEST_CHECK(data && data->rasr);
  (void)privilege;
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
  uintptr_t sp = caller->sp;
  Task_Replace(0, Entry, 0, T_KERNEL);
  Task_Replace("bad", 0, 0, T_KERNEL);
  Task_Replace("bad", Entry, 0, (enum task_privilege)2);
  caller->privilege = T_USER;
  Task_Replace("bad", Entry, 0, T_KERNEL);
  caller->privilege = T_KERNEL;
  TEST_CHECK(current_task == caller && caller->tid == tid && caller->sp == sp);
  TEST_CHECK(caller->state == T_RUNNING);
}

static void Test_Task_Wait(void) {
  task_t *saved = current_task;
  task_t *target = Get_Task(Task_Create("target", Entry, 0, T_KERNEL));
  task_t *a = Get_Task(Task_Create("a", Entry, 0, T_KERNEL));
  task_t *b = Get_Task(Task_Create("b", Entry, 0, T_KERNEL));
  task_t *c = Get_Task(Task_Create("c", Entry, 0, T_KERNEL));
  TEST_CHECK(target && a && b && c);
  current_task = a;
  a->state = T_RUNNING;
  TEST_CHECK(Task_Wait(0) == EOS_ERR_INVALID_ARGUMENT);
  TEST_CHECK(Task_Wait(a->tid) == EOS_ERR_INVALID_ARGUMENT);
  TEST_CHECK(Task_Wait(UINT32_MAX) == EOS_ERR_NO_ENTRY);
  TEST_CHECK(Task_Wait(target->tid) == EOS_ERR_OK);
  TEST_CHECK(a->state == T_BLOCKED && a->wait_target == target);

  current_task = target;
  target->state = T_RUNNING;
  TEST_CHECK(Task_Wait(a->tid) == EOS_ERR_BUSY);
  TEST_CHECK(target->state == T_RUNNING);
  target->state = T_READY;
  current_task = b;
  b->state = T_RUNNING;
  TEST_CHECK(Task_Wait(target->tid) == EOS_ERR_OK);
  current_task = c;
  c->state = T_RUNNING;
  TEST_CHECK(Task_Wait(target->tid) == EOS_ERR_OK);
  current_task = saved;
  TEST_CHECK(Task_Fault_Delete(b) == b->tid);
  TEST_CHECK(b->state == T_ZOMBIE && !b->wait_target && !b->wait_node.next);
  TEST_CHECK(c->wait_node.next == &a->wait_node);
  TEST_CHECK(Task_Fault_Delete(target) == target->tid);
  TEST_CHECK(a->state == T_BLOCKED && c->state == T_BLOCKED);
  TEST_CHECK(Task_Wait(target->tid) == EOS_ERR_OK);
  TEST_CHECK(saved->state == T_BLOCKED && saved->wait_target == target);
  Task_Free(target);
  TEST_CHECK(saved->state == T_READY && !saved->wait_target);
  saved->state = T_RUNNING;
  TEST_CHECK(a->state == T_READY && c->state == T_READY);
  TEST_CHECK(!a->wait_target && !c->wait_target && !c->wait_node.next);
  TEST_CHECK(!target->waiters_list_root && b->state == T_ZOMBIE);
  TEST_CHECK(Task_Wait(target->tid) == EOS_ERR_OK);
  Task_Free(a);
  Task_Free(b);
  Task_Free(c);
}

static void Test_Free_Waiter_Head(void) {
  task_t *saved = current_task;
  task_t *target = Get_Task(Task_Create("target", Entry, 0, T_KERNEL));
  task_t *head = Get_Task(Task_Create("head", Entry, 0, T_KERNEL));
  task_t *tail = Get_Task(Task_Create("tail", Entry, 0, T_KERNEL));
  TEST_CHECK(target && head && tail);
  current_task = tail;
  tail->state = T_RUNNING;
  TEST_CHECK(Task_Wait(target->tid) == EOS_ERR_OK);
  current_task = head;
  head->state = T_RUNNING;
  TEST_CHECK(Task_Wait(target->tid) == EOS_ERR_OK);
  current_task = target;
  target->state = T_RUNNING;
  TEST_CHECK(target->waiters_list_root == &head->wait_node);
  Task_Free(head);
  TEST_CHECK(target->waiters_list_root == &tail->wait_node);
  TEST_CHECK(!head->wait_target && !head->wait_node.next);
  Kernel_Exit();
  TEST_CHECK(tail->state == T_READY && !tail->wait_target);
  Scheduler_Switch();
  TEST_CHECK(current_task == tail);
  current_task = saved;
  Task_Free(tail);
}

int main(void) {
  int parameter = 42;
  test_current_task.state = T_RUNNING;
  test_current_task.privilege = T_USER;
  mpu_regions_t builtin = pMpu_Builtin_Regions(T_USER);
  TEST_CHECK(!pMpu_Set_Region(&test_current_task.text, &builtin.text,
                              MPU_ACC_FULL_RO_X));
  TEST_CHECK(!pMpu_Set_Region(&test_current_task.data, &builtin.data,
                              MPU_ACC_FULL_RW));
  test_current_task.regions = builtin;
  current_task = &test_current_task;

  Test_Task_Wait();
  Test_Free_Waiter_Head();
  TEST_CHECK(Task_Create(0, Entry, &parameter, T_USER) == 0);
  TEST_CHECK(Task_Create("invalid", 0, &parameter, T_USER) == 0);
  TEST_CHECK(
      Task_Create("invalid", Entry, &parameter, (enum task_privilege)2) == 0);

  tid_t first_tid = Task_Create("first", Entry, &parameter, T_USER);
  uintptr_t first_stack = last_stack;
  TEST_CHECK(last_entry == Entry && last_param == &parameter);
  tid_t second_tid = Task_Create("second", Entry, 0, T_KERNEL);
  uintptr_t second_stack = last_stack;
  TEST_CHECK(last_entry == Entry && last_param == 0);
  tid_t third_tid = Task_Create("third", Entry, 0, T_USER);
  uintptr_t third_stack = last_stack;
  TEST_CHECK(first_tid != 0 && second_tid != 0 && third_tid != 0);
  TEST_CHECK(first_tid != second_tid && second_tid != third_tid);
  TEST_CHECK(first_stack != second_stack && first_stack != third_stack);

  task_t *first = Get_Task(first_tid);
  task_t *second = Get_Task(second_tid);
  task_t *third = Get_Task(third_tid);
  TEST_CHECK(first != 0 && second != 0 && third != 0);
  TEST_CHECK(first->state == T_READY && first->privilege == T_USER);
  TEST_CHECK(first->entry == Entry && first->name[0] == 'f');
  TEST_CHECK(first->text.base == test_current_task.text.base &&
             first->text.rasr == test_current_task.text.rasr);
  TEST_CHECK(first->data.base == test_current_task.data.base &&
             first->data.rasr == test_current_task.data.rasr);
  TEST_CHECK(first->regions.text.base == builtin.text.base &&
             first->regions.text.size == builtin.text.size);
  TEST_CHECK(first->regions.data.base == builtin.data.base &&
             first->regions.data.size == builtin.data.size);
  TEST_CHECK(first->regions.stack.base != third->regions.stack.base);
  TEST_CHECK(first->regions.stack.base ==
             first->stack_guard.base + GUARD_REGION_SIZE);
  TEST_CHECK(first->stack_guard.base != third->stack_guard.base);
  TEST_CHECK(Task_Stack_Top(first) - first->stack_guard.base ==
             GUARD_REGION_SIZE + TASK_STACK_SIZE * sizeof(uint32_t));
  TEST_CHECK(Task_Stack_Top(second) - second->stack_guard.base ==
             GUARD_REGION_SIZE + TASK_STACK_SIZE * sizeof(uint32_t));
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

  TEST_CHECK(Task_Wait(first_tid) == EOS_ERR_NO_ENTRY);
  Test_Replace_Errors();
  TEST_PASS("task tests passed");
}
