/* Platform memory map values are configured from memory_map.cmake. */

/* Entry Point */
ENTRY(Reset_Handler)
/* Pull the driver from PORT_LIB even before the ENX loader is linked. */
EXTERN(Flash_Reprogram_From_Ram)

/* Specify the memory areas */
MEMORY
{
  FLASH_BOOT (rx) : ORIGIN = @ENERGOS_FLASH_BOOT_BASE@, LENGTH = @ENERGOS_FLASH_BOOT_SIZE@
  FLASH_KERNEL (rx) : ORIGIN = @ENERGOS_FLASH_KERNEL_BASE@, LENGTH = @ENERGOS_FLASH_KERNEL_SIZE@
  FLASH_USER_LOAD (rx) : ORIGIN = @ENERGOS_USER0_FLASH_BASE@, LENGTH = @ENERGOS_FLASH_USER_LOAD_SIZE@
  FLASH_USER (rx) : ORIGIN = @ENERGOS_USER3_FLASH_BASE@, LENGTH = @ENERGOS_USER3_FLASH_SIZE@

  RAM_KERNEL (rw) : ORIGIN = @ENERGOS_SRAM_BASE@, LENGTH = @ENERGOS_RAMFUNC_KERNEL_BASE@ - @ENERGOS_SRAM_BASE@
  RAMFUNC_KERNEL (rx) : ORIGIN = @ENERGOS_RAMFUNC_KERNEL_BASE@, LENGTH = @ENERGOS_RAMFUNC_KERNEL_SIZE@
  RAM_USER (rw) : ORIGIN = @ENERGOS_SRAM_USER_BASE@, LENGTH = @ENERGOS_SRAM_USER_SIZE@

  PERIPH (rw)    : ORIGIN = @ENERGOS_PERIPH_BASE@, LENGTH = @ENERGOS_PERIPH_SIZE@
  PRIV_PERIPH (rw) : ORIGIN = @ENERGOS_PRIV_PERIPH_BASE@, LENGTH = @ENERGOS_PRIV_PERIPH_SIZE@
}

/* Reserve the top of kernel SRAM for the main/exception stack. */
_estack = @ENERGOS_SRAM_KERNEL_END@;

/* Define output sections */
SECTIONS
{
  /* The startup code goes first into FLASH_BOOT */
  .isr_vector :
  {
    . = ALIGN(4);
    KEEP(*(.isr_vector)) /* Startup code */
    . = ALIGN(4);
  } >FLASH_BOOT

  /* Small support libraries share the boot area with the vector table.
   * They are placed smallest-first so the remaining, larger libraries stay
   * in FLASH_KERNEL. */
  .boot_text :
  {
    . = ALIGN(4);

    *libgcc.a:*(.text .text.* .glue_7 .glue_7t)
    *libMIDDLEWARE.a:*(.text .text.* .glue_7 .glue_7t)
    *libPORT_LIB.a:*(.text .text.* .glue_7 .glue_7t .eh_frame)

    . = ALIGN(4);
  } >FLASH_BOOT

  /* The kernel program code and the large support libraries go into
   * FLASH_KERNEL. */
  .kernel_text :
  {
    . = ALIGN(4);

    *CMakeFiles/energos.elf.dir/*.obj(.text .text.* .glue_7 .glue_7t .eh_frame)
    *libHAL.a:*(.text .text.* .glue_7 .glue_7t .eh_frame)
    *libLFS.a:*(.text .text.* .glue_7 .glue_7t .eh_frame)
    *libLFS_PORT.a:*(.text .text.* .glue_7 .glue_7t .eh_frame)
    *(.glue_7 .glue_7t .vfp11_veneer .v4_bx .iplt)

    KEEP (*(.init))
    KEEP (*(.fini))

    . = ALIGN(4);
  } >FLASH_KERNEL

  /* Public user API lives at the beginning of FLASH_USER. The fixed-size
   * padding makes it one MPU-aligned shared region that stays mapped even
   * when a task gets its own executable region. */
  .shared_text :
  {
    __shared_text_start = .;
    . = ALIGN(4);
    *(.shared_text .shared_text*)
    *libSYSCALL_ABI.a:*(.text .text.* .glue_7 .glue_7t .eh_frame)
    *libUSER.a:*(.text .text.* .glue_7 .glue_7t .eh_frame)
    *libUTILITY.a:*(.text .text.* .glue_7 .glue_7t .eh_frame)
    *(.shared_rodata .shared_rodata*)
    *libUSER.a:*(.rodata .rodata.*)
    *libSYSCALL_ABI.a:*(.rodata .rodata.*)
    *libUTILITY.a:*(.rodata .rodata.*)
    . = ALIGN(4);
    __shared_used_end = .;
    . = __shared_text_start + 16K;
    __shared_text_end = .;
  } >FLASH_USER

  ASSERT(__shared_used_end <= __shared_text_end,
         "Public API shared region exceeds 16 KiB")

  /* Shared API code must be purely read-only. Capture any writable sections
   * emitted by shared libraries so a link fails instead of silently placing
   * them in RAM that is not available to unprivileged tasks. */
  .shared_data :
  {
    *libSYSCALL_ABI.a:*(.data .data.*)
    *libUSER.a:*(.data .data.*)
    *libUTILITY.a:*(.data .data.*)
  } >FLASH_USER
  ASSERT(SIZEOF(.shared_data) == 0,
         "Shared API must not contain writable initialized data")

  /* The user program code and other data goes into FLASH_USER */
  .user_text :
    {
    . = ALIGN(4);
    *(.user_text .user_text*)
    *libAPPS.a:*(.text .text.* .glue_7 .glue_7t .eh_frame)
    . = ALIGN(4);
  } >FLASH_USER

  /* Constant kernel data goes into FLASH_KERNEL */
  /* .rodata sections (constants, strings, etc.) */
  .kernel_rodata :
  {
    . = ALIGN(4);
    *CMakeFiles/energos.elf.dir/*.obj(.rodata .rodata.*)
    *libPORT_LIB.a:*(.rodata .rodata.*)
    *libHAL.a:*(.rodata .rodata.*)
    *libgcc.a:*(.rodata .rodata.*)
    *libLFS.a:*(.rodata .rodata.*)
    *libLFS_PORT.a:*(.rodata .rodata.*)
    *libMIDDLEWARE.a:*(.rodata .rodata.*)
    . = ALIGN(4);
  } >FLASH_KERNEL

  /* Constant user data goes into FLASH_USER */
  /* .rodata sections (constants, strings, etc.) */
  .user_rodata :
  {
    . = ALIGN(4);
    *(.user_rodata .user_rodata.*)
    *libAPPS.a:*(.rodata .rodata.*)
    . = ALIGN(4);
  } >FLASH_USER

  .ARM.extab   : { *(.ARM.extab* .gnu.linkonce.armextab.*) } >FLASH_KERNEL
  .ARM : {
    __idx_start = .;
    *(.ARM.exidx*)
    __exidx_end = .;
  } >FLASH_KERNEL
  
  .preinit_array     :
  {
    PROVIDE_HIDDEN (__preinit_array_start = .);
    KEEP (*(.preinit_array*))
    PROVIDE_HIDDEN (__preinit_array_end = .);
  } >FLASH_KERNEL
  .init_array :
  {
    PROVIDE_HIDDEN (__init_array_start = .);
    KEEP (*(SORT(.init_array.*)))
    KEEP (*(.init_array*))
    PROVIDE_HIDDEN (__init_array_end = .);
  } >FLASH_KERNEL
  .fini_array :
  {
    PROVIDE_HIDDEN (__fini_array_start = .);
    KEEP (*(SORT(.fini_array.*)))
    KEEP (*(.fini_array*))
    PROVIDE_HIDDEN (__fini_array_end = .);
  } >FLASH_KERNEL

  /* used by the startup to initialize data */
  _sikerneldata = LOADADDR(.kernel_data);
  _siuserdata = LOADADDR(.user_data);

  /* Initialized data sections goes into RAM, load LMA copy after code */
  .kernel_data : 
  {
    . = ALIGN(4);
    _kernel_sdata = .;        /* create a global symbol at data start */
    *CMakeFiles/energos.elf.dir/*.obj(.data .data.*)
    *libPORT_LIB.a:*(.data .data.*)
    *libHAL.a:*(.data .data.*)
    *libLFS.a:*(.data .data.*)
    *libLFS_PORT.a:*(.data .data.*)
    *libMIDDLEWARE.a:*(.data .data.*)
    *(.igot.plt)

    . = ALIGN(4);
    _kernel_edata = .;        /* define a global symbol at data end */
  } >RAM_KERNEL AT> FLASH_KERNEL

  .user_data : 
  {
    . = ALIGN(4);
    _user_sdata = .;        /* create a global symbol at data start */

    *(.user_data user_data*)
    *libAPPS.a:*(.data .data.*)

    . = ALIGN(4);
    _user_edata = .;        /* define a global symbol at data end */
  } >RAM_USER AT> FLASH_USER

  .shared_bss (NOLOAD) :
  {
    *libSYSCALL_ABI.a:*(.bss .bss.* COMMON)
    *libUSER.a:*(.bss .bss.* COMMON)
    *libUTILITY.a:*(.bss .bss.* COMMON)
  } >RAM_USER
  ASSERT(SIZEOF(.shared_bss) == 0,
         "Shared API must not contain writable zero-initialized data")
  
  /* Uninitialized data section */
  . = ALIGN(4);
  .kernel_bss (NOLOAD) :
  {
    /* This is used by the startup in order to initialize the .bss secion */
    _sbss = .;         /* define a global symbol at bss start */
    __kernel_bss_start__ = _sbss;
    *(.kernel_bss .kernel_bss.*)
    *CMakeFiles/energos.elf.dir/*.obj(.bss .bss.* COMMON)
    *libPORT_LIB.a:*(.bss .bss.* COMMON)
    *libHAL.a:*(.bss .bss.* COMMON)
    *libLFS.a:*(.bss .bss.* COMMON)
    *libLFS_PORT.a:*(.bss .bss.* COMMON)
    *libMIDDLEWARE.a:*(.bss .bss.* COMMON)

    . = ALIGN(4);
    _ebss = .;         /* define a global symbol at bss end */
    __kernel_bss_end__ = _ebss;
  } >RAM_KERNEL

  . = ALIGN(4);
  .user_bss (NOLOAD) :
  {
    /* This is used by the startup in order to initialize the .bss secion */
    __user_bss_start__ = .;
    *(.user_bss .user_bss.*)
    *libAPPS.a:*(.bss .bss.* COMMON)

    . = ALIGN(4);
    __user_bss_end__ = .;
  } >RAM_USER

  .ramfunc_kernel :
  {
      . = ALIGN(4);
      __ramfunc_kernel_start__ = .;

      KEEP(*(.ramfunc_kernel .ramfunc_kernel.*))

      . = ALIGN(4);
      __ramfunc_kernel_end__ = .;
  } > RAMFUNC_KERNEL AT> FLASH_KERNEL

  ASSERT(LENGTH(RAMFUNC_KERNEL) >= 32 &&
         (LENGTH(RAMFUNC_KERNEL) & (LENGTH(RAMFUNC_KERNEL) - 1)) == 0 &&
         (ORIGIN(RAMFUNC_KERNEL) % LENGTH(RAMFUNC_KERNEL)) == 0,
         "Invalid RAM function MPU region size or alignment")
  ASSERT(SIZEOF(.ramfunc_kernel) > 0 &&
         SIZEOF(.ramfunc_kernel) <= LENGTH(RAMFUNC_KERNEL),
         "Missing or oversized kernel RAM functions")
  ASSERT(ORIGIN(RAMFUNC_KERNEL) + LENGTH(RAMFUNC_KERNEL) <=
         _estack - @ENERGOS_KERNEL_STACK_SIZE@, "RAM functions overlap MSP")
  __ramfunc_kernel_load__ = LOADADDR(.ramfunc_kernel);


  
  __boot_text_start   = ORIGIN(FLASH_BOOT);
  __boot_text_end     = ORIGIN(FLASH_BOOT) + LENGTH(FLASH_BOOT);

  __kernel_text_start = ORIGIN(FLASH_KERNEL);
  __kernel_text_end   = ORIGIN(FLASH_KERNEL) + LENGTH(FLASH_KERNEL);
  __kernel_ram_start  = ORIGIN(RAM_KERNEL);
  __kernel_ram_end    = _estack;

  __user_text_start     = ORIGIN(FLASH_USER);
  __user_text_end     = ORIGIN(FLASH_USER) + LENGTH(FLASH_USER);
  __user_load_text_start   = ORIGIN(FLASH_USER_LOAD);
  __user_load_text_end     = ORIGIN(FLASH_USER_LOAD) + LENGTH(FLASH_USER_LOAD);
  __user_ram_start    = ORIGIN(RAM_USER);
  __user_ram_end      = ORIGIN(RAM_USER) + LENGTH(RAM_USER);

  __user_slots_count      = @ENERGOS_USER_SLOTS_COUNT@;
  __user_slot0_text_start = @ENERGOS_USER0_FLASH_BASE@;
  __user_slot0_text_end   = @ENERGOS_USER0_FLASH_BASE@ + @ENERGOS_USER0_FLASH_SIZE@;
  __user_slot1_text_start = @ENERGOS_USER1_FLASH_BASE@;
  __user_slot1_text_end   = @ENERGOS_USER1_FLASH_BASE@ + @ENERGOS_USER1_FLASH_SIZE@;
  __user_slot2_text_start = @ENERGOS_USER2_FLASH_BASE@;
  __user_slot2_text_end   = @ENERGOS_USER2_FLASH_BASE@ + @ENERGOS_USER2_FLASH_SIZE@;
  __user_slot3_text_start = @ENERGOS_SLOT3_FLASH_BASE@;
  __user_slot3_text_end   = @ENERGOS_SLOT3_FLASH_BASE@ + @ENERGOS_SLOT3_FLASH_SIZE@;
  __user_slot4_text_start = @ENERGOS_SLOT4_FLASH_BASE@;
  __user_slot4_text_end   = @ENERGOS_SLOT4_FLASH_BASE@ + @ENERGOS_SLOT4_FLASH_SIZE@;

  __user_slot0_ram_start = @ENERGOS_USER0_RAM_BASE@;
  __user_slot0_ram_end   = @ENERGOS_USER0_RAM_BASE@ + @ENERGOS_USER0_RAM_SIZE@;
  __user_slot1_ram_start = @ENERGOS_USER1_RAM_BASE@;
  __user_slot1_ram_end   = @ENERGOS_USER1_RAM_BASE@ + @ENERGOS_USER1_RAM_SIZE@;
  __user_slot2_ram_start = @ENERGOS_USER2_RAM_BASE@;
  __user_slot2_ram_end   = @ENERGOS_USER2_RAM_BASE@ + @ENERGOS_USER2_RAM_SIZE@;

  ASSERT(__user_bss_end__ <= @ENERGOS_USER0_RAM_BASE@,
         "Static user RAM overlaps loadable slot RAM")
  ASSERT(@ENERGOS_USER2_RAM_BASE@ + @ENERGOS_USER2_RAM_SIZE@ == __user_ram_end,
         "Loadable slot RAM does not end at the end of RAM_USER")
  ASSERT(__user_slot2_text_end == @ENERGOS_FLASH_KERNEL_BASE@,
         "Small loadable text slots do not end at FLASH_KERNEL")
  ASSERT(__user_text_end == @ENERGOS_SLOT3_FLASH_BASE@,
         "Monolithic user text does not end at the first large loadable slot")
  ASSERT(__user_slot4_text_end == @ENERGOS_FLASH_BASE@ + @ENERGOS_FLASH_SIZE@,
         "Large loadable text slots do not end at the end of flash")

  __periph_start      = ORIGIN(PERIPH);
  __periph_end        = ORIGIN(PERIPH) + LENGTH(PERIPH);

  __priv_periph_start      = ORIGIN(PRIV_PERIPH);
  __priv_periph_end        = ORIGIN(PRIV_PERIPH) + LENGTH(PRIV_PERIPH);

  /* Remove information from the standard libraries */
  /DISCARD/ :
  {
    libm.a ( * )
    /*libgcc.a ( * )*/

    *(.iplt)
    *(.rel.iplt)
    *(.igot.plt)
  }

  .ARM.attributes 0 : { *(.ARM.attributes) }
}