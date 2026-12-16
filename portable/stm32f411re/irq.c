
#include "irq.h"

#include <stdint.h>

#include "cmsis_gcc.h"
#include "kernel/task.h"
#include "scheduler.h"
#include "stm32f411xe.h"
#include "stm32f4xx_hal.h"
#include "syscall.h"
#include "uart.h"
#include "util/string.h"
#include "util/util.h"

#if KERNEL_CORE_COUNT != 1
#error "The STM32F411RE port only supports single-core builds"
#endif

typedef struct {
  uint32_t r0;
  uint32_t r1;
  uint32_t r2;
  uint32_t r3;
  uint32_t r12;
  uint32_t lr;
  uint32_t pc;
  uint32_t psr;
} handler_frame_t;

// Switches to the stack that is needed and pushes lr register to the stack.
#define Fault_Handler_Prologue() \
  __asm volatile(                \
      "tst lr, #4      \n"       \
      "ite eq          \n"       \
      "mrseq r0, msp   \n"       \
      "mrsne r0, psp   \n"       \
      "mov r1, lr      \n")

// Fault handlers must not take sem_tx or use the UART queue: the crashed task
// may hold them. Format numbers locally and go through the emergency writer.
static void Fault_Write(const char *str) {
  pUART_Send_Emergency(UART_CHANNEL_USER, (const uint8_t *)str, strlen(str));
}

static void Fault_Write_Hex(uint32_t value) {
  char buffer[HEX_BUFFER_SIZE];
  size_t size = itox(value, buffer, sizeof(buffer));
  pUART_Send_Emergency(UART_CHANNEL_USER, (const uint8_t *)buffer, size);
}

static void Fault_Write_Int(int32_t value) {
  char buffer[INT_BUFFER_SIZE];
  size_t size = itoa(value, buffer, sizeof(buffer));
  pUART_Send_Emergency(UART_CHANNEL_USER, (const uint8_t *)buffer, size);
}

static void Read_Registers(handler_frame_t *regs) {
  Fault_Write("PC: ");
  Fault_Write_Hex(regs->pc);

  Fault_Write("\r\nLR: ");
  Fault_Write_Hex(regs->lr);

  Fault_Write("\r\nCFSR: ");  // Configurable Fault Status Register
  Fault_Write_Hex(SCB->CFSR);

  Fault_Write("\r\nHFSR: ");  // HardFault Status Register
  Fault_Write_Hex(SCB->HFSR);

  Fault_Write("\r\nMMFAR: ");  // MemManage Fault Address Register
  Fault_Write_Hex(SCB->MMFAR);

  Fault_Write("\r\nBFAR: ");
  Fault_Write_Hex(SCB->BFAR);  // BusFault Address Register
  Fault_Write("\r\n");

  Fault_Write("PRIMASK=");
  Fault_Write_Int((int32_t)__get_PRIMASK());
  Fault_Write("\r\n");

  Fault_Write("FAULTMASK=");
  Fault_Write_Int((int32_t)__get_FAULTMASK());
  Fault_Write("\r\n");
}

static void Delete_Task_Elegantly(const char *msg, task_t *t) {
  if (msg) Fault_Write(msg);
  if (t) {
    Fault_Write("Delete task with TID = ");
    Fault_Write_Int(t->tid);
    Fault_Write("\n\r");
    Task_Fault_Delete(t);
  } else {
    Fault_Write("NULL current task\n\r");
  }
}

extern void Syscall_Handler(uint32_t sysnum, uint32_t arg0, uint32_t arg1,
                            uint32_t arg2, uint32_t arg3, uint32_t *ret);

void pPend_Task_Switch(void) {
  // Pend PendSV interrupt
  SCB->ICSR |= SCB_ICSR_PENDSVSET_Msk;
  // Data syncronization barrier
  __DSB();
  // Instruction syncronization barrier
  __ISB();
}

void SVC_Handler_C(uint32_t *stack_frame) {
  /*
      Exception stack frame has
      R0, R1, R2, R3, R12, LR, return address and RETPSR
      registers on the stack in order.
  */

  // r0 carries the syscall number; arguments occupy r1-r3 and r12.
  Syscall_Handler(stack_frame[0], stack_frame[1], stack_frame[2],
                  stack_frame[3], stack_frame[4], &stack_frame[0]);
}

void SysTick_Handler(void) {
  static uint32_t task_time_switch_ms = 0;
  HAL_IncTick();
  if (++task_time_switch_ms >= CONTEXT_SWITCH_TICKS) {
    if (Get_Current_Task() != 0) pPend_Task_Switch();
    task_time_switch_ms = 0;
  }
}

void HardFault_Handler(void) __attribute__((naked));
void HardFault_Handler(void) {
  Fault_Handler_Prologue();
  __asm volatile("b HardFault_Handler_C \n");
}

void MemFault_Handler_C(handler_frame_t *regs, uint32_t exc_return);

extern void pSet_Current_Task_Context(void);
extern void Scheduler_Switch(void);

// CFSR and HFSR bits are sticky. Clear them after reporting, otherwise a later
// unrelated fault would still show the old MemManage/guard status.
static void Clear_Fault_Status(void) {
  SCB->CFSR = SCB->CFSR;
  SCB->HFSR = SCB->HFSR;
  __DSB();
}

// Switch away from the faulting task.
//
// If the fault happened in thread mode (bit 2 of EXC_RETURN is set) the frame
// on PSP is a normal task frame, so we can jump straight to the next task.
//
// If the fault happened while an exception frame was being stacked, EXC_RETURN
// has bit 2 clear and a configurable-priority exception (usually SVCall) is
// still active. Jumping to thread mode directly would raise INVPC. Instead we
// rewrite the stacked return address to pJump_Task and return normally
// from the fault; that trampoline then performs a valid exception return from
// the active exception to the next task.
static void Fault_Switch(handler_frame_t *regs, uint32_t exc_return) {
  (void)regs;
  (void)exc_return;
  Clear_Fault_Status();
  Scheduler_Switch();
  pSet_Current_Task_Context();
  // if MSP is set (nested exception)
  // all tasks use PSP
  if ((exc_return & 0x4u) == 0u) {
    regs->pc = ((uint32_t)pJump_Task) | 1u;
    return;
  }
  // else PSP is set
#ifdef DEBUG
  Fault_Write("PRIMASK=");
  Fault_Write_Int((int32_t)__get_PRIMASK());
  Fault_Write("\r\n");
  Fault_Write("FAULTMASK=");
  Fault_Write_Int((int32_t)__get_FAULTMASK());
  Fault_Write("\r\n");
#endif
  pJump_Task();
}

void HardFault_Handler_C(handler_frame_t *regs, uint32_t exc_return) {
  Read_Registers(regs);
  Delete_Task_Elegantly("Hard Fault Detected!\r\n", Get_Current_Task());
  Fault_Switch(regs, exc_return);
}

uint32_t pIRQ_Save(void) {
  uint32_t primask = __get_PRIMASK();
  __disable_irq();
  return primask;
}
void pIRQ_Restore(uint32_t state) { __set_PRIMASK(state); }

uint32_t pGet_Core_Id(void) { return 0; }

void pDisable_IRQ(void) { __disable_irq(); }

void pEnable_IRQ(void) { __enable_irq(); }

uint32_t pSystem_Call(uint32_t sysnum) {
  register uint32_t r0 __asm__("r0") = sysnum;
  __asm volatile("svc 0" : "+r"(r0) : : "memory");
  return r0;
}

uint32_t pSystem_Call_Arg1(uint32_t sysnum, uint32_t arg0) {
  register uint32_t r0 __asm__("r0") = sysnum;
  register uint32_t r1 __asm__("r1") = arg0;
  __asm volatile("svc 0" : "+r"(r0) : "r"(r1) : "memory");
  return r0;
}

uint32_t pSystem_Call_Arg2(uint32_t sysnum, uint32_t arg0, uint32_t arg1) {
  register uint32_t r0 __asm__("r0") = sysnum;
  register uint32_t r1 __asm__("r1") = arg0;
  register uint32_t r2 __asm__("r2") = arg1;
  __asm volatile("svc 0" : "+r"(r0) : "r"(r1), "r"(r2) : "memory");
  return r0;
}

uint32_t pSystem_Call_Arg3(uint32_t sysnum, uint32_t arg0, uint32_t arg1,
                           uint32_t arg2) {
  register uint32_t r0 __asm__("r0") = sysnum;
  register uint32_t r1 __asm__("r1") = arg0;
  register uint32_t r2 __asm__("r2") = arg1;
  register uint32_t r3 __asm__("r3") = arg2;
  __asm volatile("svc 0" : "+r"(r0) : "r"(r1), "r"(r2), "r"(r3) : "memory");
  return r0;
}

uint32_t pSystem_Call_Arg4(uint32_t sysnum, uint32_t arg0, uint32_t arg1,
                           uint32_t arg2, uint32_t arg3) {
  register uint32_t r0 __asm__("r0") = sysnum;
  register uint32_t r1 __asm__("r1") = arg0;
  register uint32_t r2 __asm__("r2") = arg1;
  register uint32_t r3 __asm__("r3") = arg2;
  register uint32_t r12 __asm__("r12") = arg3;
  __asm volatile("svc 0"
                 : "+r"(r0)
                 : "r"(r1), "r"(r2), "r"(r3), "r"(r12)
                 : "memory");
  return r0;
}

__attribute__((naked)) void MemFault_Handler(void);
void MemFault_Handler(void) {
  Fault_Handler_Prologue();
  __asm volatile("b MemFault_Handler_C \n");
}

void MemFault_Handler_C(handler_frame_t *regs, uint32_t exc_return) {
  task_t *task = Get_Current_Task();
  const char *msg = "MemFault\n\r";
#ifdef DEBUG
  Read_Registers(regs);

  uint32_t g_fault_status = SCB->CFSR;    // Configurable Fault Status Register
  uint32_t g_fault_address = SCB->MMFAR;  // MemManage Fault Address Register

  if (g_fault_status & (1 << 7)) {
    Fault_Write("Task violated memory at address: ");
    Fault_Write_Hex(g_fault_address);
    Fault_Write("\r\n");
  } else {
    Fault_Write("Memory violation, but MMFAR is not valid!\r\n");
  }

  if (g_fault_status & (1 << 0))
    Fault_Write("Instruction access violation\r\n");
  if (g_fault_status & (1 << 1)) Fault_Write("Data access violation\r\n");
  if (g_fault_status & (1 << 3))
    Fault_Write("Access violation on an EXC_RETURN\r\n");
  if (g_fault_status & (1 << 4))
    Fault_Write("Stacking error, stack overflow!\r\n");
#endif
  Delete_Task_Elegantly(msg, task);
  Fault_Switch(regs, exc_return);
}
