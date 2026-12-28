ENTRY(Reset_Handler)

MEMORY
{
  FLASH (rx) : ORIGIN = 0x08000000, LENGTH = 1024K
  RAM (rwx) : ORIGIN = 0x20000000, LENGTH = 128K
}

__stack_top = ORIGIN(RAM) + LENGTH(RAM);

/* Addresses referenced by the MPU context-switch code. */
__kernel_text_start = ORIGIN(FLASH);
__kernel_text_end = __kernel_text_start + 0x10000;
__kernel_ram_start = ORIGIN(RAM);
__kernel_ram_end = ORIGIN(RAM) + 0x10000;
PROVIDE(__user_text_start = ORIGIN(FLASH) + 0x20000);
PROVIDE(__user_text_end = __user_text_start + 0x20000);
PROVIDE(__user_ram_start = __kernel_ram_end);
__user_slot0_ram_start = __user_ram_start + 0xA000;
PROVIDE(__user_ram_end = ORIGIN(RAM) + LENGTH(RAM));
__user_load_text_start = ORIGIN(FLASH) + 0x4000;
__user_load_text_end = ORIGIN(FLASH) + 0x10000;
__shared_text_start = ORIGIN(FLASH) + 0x20000;
__shared_text_end = __shared_text_start + 0x4000;

SECTIONS
{
  .isr_vector : { KEEP(*(.isr_vector)) } > FLASH
  .text :
  {
    *(.text.Reset_Handler)
    *(.text .text.*)
    *(.rodata .rodata.*)
    . = ALIGN(4);
  } > FLASH
  .data :
  {
    . = ALIGN(4);
    _sdata = .;
    *(.data .data.*)
    . = ALIGN(4);
    _edata = .;
  } > RAM AT> FLASH
  _sidata = LOADADDR(.data);
  .test_slot 0x08008000 : { *(.test_slot) } > FLASH
  .bss (NOLOAD) :
  {
    . = ALIGN(4);
    _sbss = .;
    *(.bss .bss.* COMMON)
    . = ALIGN(4);
    _ebss = .;
  } > RAM
  .user_bss __user_ram_start (NOLOAD) : { *(.user_bss) } > RAM
  ASSERT(SIZEOF(.user_bss) <= 0xA000, "User stacks overlap the slots")
}
