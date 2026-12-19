ENTRY(_start)

/* Fixed execution-slot profile generated from
 * portable/stm32f411re/memory_map.cmake. */

MEMORY
{
  TEXT (rx) : ORIGIN = @SLOT_TEXT_BASE@, LENGTH = @SLOT_TEXT_SIZE@
  DATA (rw) : ORIGIN = @SLOT_DATA_BASE@, LENGTH = @SLOT_DATA_SIZE@
}

SECTIONS
{
    .text : {
        __text_start__ = .;
        KEEP(*(.text._start))
        *(.text .text.*)
        *(.rodata .rodata.*)
        . = ALIGN(4);
        __text_end__ = .;
    } > TEXT

    .data : {
        __data_start__ = .;
        *(.data .data.*)
        . = ALIGN(4);
        __data_end__ = .;
    } > DATA AT> TEXT

    __data_load_start__ = LOADADDR(.data);
    __data_load_end__ = LOADADDR(.data) + SIZEOF(.data);

    .bss (NOLOAD) : {
        __bss_start__ = .;
        *(.bss .bss.* COMMON)
        . = ALIGN(4);
        __bss_end__ = .;
    } > DATA

    __stack_guard_start__ = ALIGN(__bss_end__, 256);
    __stack_guard_end__ = __stack_guard_start__ + @ENERGOS_LOADABLE_GUARD_REGION_SIZE@;
    __stack_bottom__ = __stack_guard_end__;
    __stack_top__ = ORIGIN(DATA) + LENGTH(DATA);

    ASSERT(__stack_top__ >= __stack_bottom__ + @ENERGOS_LOADABLE_MIN_STACK_SIZE@,
           "stack and guard region do not fit in slot RAM")

    /DISCARD/ : {
        *(.ARM.exidx*)
        *(.comment)
        *(.note*)
    }
}
