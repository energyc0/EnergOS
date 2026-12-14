
#include "irq.h"

#include <stdint.h>

#include "cmsis_gcc.h"
#include "kernel/task.h"
#include "scheduler.h"
#include "stm32f411xe.h"
#include "stm32f4xx_hal.h"
#include "syscall.h"
#include "uart.h"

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

static void Read_Registers(handler_frame_t *regs) {
  pUART_Send_String(UART_CHANNEL_USER, (uint8_t *)"PC: ");
  pUART_Send_Hex(UART_CHANNEL_USER, regs->pc);

  pUART_Send_String(UART_CHANNEL_USER, (uint8_t *)"\r\nLR: ");
  pUART_Send_Hex(UART_CHANNEL_USER, regs->lr);

  pUART_Send_String(
      UART_CHANNEL_USER,
      (uint8_t *)"\r\nCFSR: ");  // Configurable Fault Status Register
  pUART_Send_Hex(UART_CHANNEL_USER, SCB->CFSR);

  pUART_Send_String(UART_CHANNEL_USER,
                    (uint8_t *)"\r\nHFSR: ");  // HardFault Status Register
  pUART_Send_Hex(UART_CHANNEL_USER, SCB->HFSR);

  pUART_Send_String(
      UART_CHANNEL_USER,
      (uint8_t *)"\r\nMMFAR: ");  // MemManage Fault Address Register
  pUART_Send_Hex(UART_CHANNEL_USER, SCB->MMFAR);

  pUART_Send_String(UART_CHANNEL_USER, (uint8_t *)"\r\nBFAR: ");
  pUART_Send_Hex(UART_CHANNEL_USER, SCB->BFAR);  // BusFault Address Register
  pUART_Send_String(UART_CHANNEL_USER, (uint8_t *)"\r\n");
}

static void Delete_Task_Elegantly(const char *msg, task_t *t) {
  if (msg) pUART_Send_String(UART_CHANNEL_USER, (const uint8_t *)msg);
  if (t) {
    pUART_Send_String(UART_CHANNEL_USER,
                      (const uint8_t *)"Delete task with TID = ");
    pUART_Send_Int(UART_CHANNEL_USER, t->tid);
    pUART_Send_String(UART_CHANNEL_USER, (const uint8_t *)"\n\r");
    Task_Delete(t);
  } else {
    pUART_Send_String(UART_CHANNEL_USER,
                      (const uint8_t *)"NULL current task\n\r");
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
  __asm volatile(
      "tst lr, #4      \n"
      "ite eq          \n"
      "mrseq r0, msp   \n"
      "mrsne r0, psp   \n"
      "mov r1, lr      \n"
      "b HardFault_Handler_C \n");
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
// rewrite the stacked return address to pJump_First_Task and return normally
// from the fault; that trampoline then performs a valid exception return from
// the active exception to the next task.
static void Fault_Switch(handler_frame_t *regs, uint32_t exc_return) {
  (void)regs;
  (void)exc_return;
  Clear_Fault_Status();
  Scheduler_Switch();
  pSet_Current_Task_Context();
  if ((exc_return & 0x4u) == 0u) {
    regs->pc = ((uint32_t)pJump_First_Task) | 1u;
    return;
  }

  pJump_First_Task();
}

void HardFault_Handler_C(handler_frame_t *regs, uint32_t exc_return) {
  // A MemManage fault that happens while the exception frame is being stacked
  // (the usual result of overflowing a stack into the guard region) is
  // escalated to a HardFault. Report the real cause instead of a generic one.
  if ((SCB->HFSR & SCB_HFSR_FORCED_Msk) && (SCB->CFSR & 0xFFu)) {
    MemFault_Handler_C(regs, exc_return);
    return;
  }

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
  __asm volatile(
      "tst lr, #4      \n"
      "ite eq          \n"
      "mrseq r0, msp   \n"
      "mrsne r0, psp   \n"
      "mov r1, lr      \n"
      "b MemFault_Handler_C \n");
}

void MemFault_Handler_C(handler_frame_t *regs, uint32_t exc_return) {
  task_t *task = Get_Current_Task();
  const char *msg = "MemFault\n\r";
#ifdef DEBUG
  Read_Registers(regs);

  uint32_t g_fault_status = SCB->CFSR;    // Configurable Fault Status Register
  uint32_t g_fault_address = SCB->MMFAR;  // MemManage Fault Address Register

  if (g_fault_status & (1 << 7)) {
    pUART_Send_String(UART_CHANNEL_USER,
                      (uint8_t *)"Task violated memory at address: ");
    pUART_Send_Hex(UART_CHANNEL_USER, g_fault_address);
    pUART_Send_String(UART_CHANNEL_USER, (uint8_t *)"\r\n");
  } else {
    pUART_Send_String(
        UART_CHANNEL_USER,
        (uint8_t *)"Memory violation, but MMFAR is not valid!\r\n");
  }

  if (g_fault_status & (1 << 0))
    pUART_Send_String(UART_CHANNEL_USER,
                      (uint8_t *)"Instruction access violation\r\n");
  if (g_fault_status & (1 << 1))
    pUART_Send_String(UART_CHANNEL_USER,
                      (uint8_t *)"Data access violation\r\n");
  if (g_fault_status & (1 << 3))
    pUART_Send_String(UART_CHANNEL_USER,
                      (uint8_t *)"Access violation on an EXC_RETURN\r\n");
  if (g_fault_status & (1 << 4))
    pUART_Send_String(UART_CHANNEL_USER,
                      (uint8_t *)"Stacking error, stack overflow!\r\n");
#endif
  Delete_Task_Elegantly(msg, task);
  Fault_Switch(regs, exc_return);
}
