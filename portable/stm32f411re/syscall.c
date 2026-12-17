#include "syscall.h"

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