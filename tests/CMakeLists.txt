cmake_minimum_required(VERSION 3.31)

add_subdirectory(on_device)

find_program(QEMU ${QEMU_SYSTEM})
if(NOT QEMU)
    message(FATAL_ERROR "qemu-system-arm is required to run the tests")
endif()

set(QEMU_TEST_HARDWARE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/hardware/${PLATFORM}")

add_library(TEST_PORT STATIC
    "${QEMU_TEST_HARDWARE_DIR}/startup.S"
    "${CMAKE_CURRENT_SOURCE_DIR}/hardware/test_port.c"
)

target_include_directories(TEST_PORT
PUBLIC
    "${PROJECT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/hardware"
)

function(add_qemu_test target)
    cmake_parse_arguments(TEST "NO_PORT_LIB;NO_USER" "" "" ${ARGN})
    add_executable(${target} ${TEST_UNPARSED_ARGUMENTS})

    target_include_directories(${target}
    PRIVATE
        "${PROJECT_SOURCE_DIR}"
        "${CMAKE_CURRENT_LIST_DIR}"
        "${PORT_DIR}"
        "${TESTS_DIR}"
        "${TESTS_DIR}/hardware"
    )

    set(TEST_LIBRARIES
        TEST_PORT
        PORT_LIB
        USER
        HAL
        UTILITY
        ${TOOLCHAIN_RUNTIME_LIBRARY}
    )
    if(TEST_NO_PORT_LIB)
        list(REMOVE_ITEM TEST_LIBRARIES PORT_LIB)
    endif()
    if(TEST_NO_USER)
        list(REMOVE_ITEM TEST_LIBRARIES USER)
    endif()
    target_link_libraries(${target}
    PRIVATE
        ${TEST_LIBRARIES}
    )

    target_compile_options(${target}
    PRIVATE
        -ffreestanding
        -fno-builtin
        -ffunction-sections
        -fdata-sections
        -Wall
        -Wextra
        -Werror
    )

    target_link_options(${target}
    PRIVATE
        -nostdlib
        "-T${QEMU_TEST_HARDWARE_DIR}/${PLATFORM}.ld"
    )

    add_test(NAME ${target}
        COMMAND
            "${QEMU}"
            -machine ${QEMU_MACHINE_TEST}
            -cpu ${CMAKE_SYSTEM_PROCESSOR}
            -display none
            -serial none
            -monitor none
            -semihosting-config enable=on,target=native
            -kernel $<TARGET_FILE:${target}>
    )
endfunction()

enable_testing()

# Model the slot separately from the QEMU harness's own DATA and BSS.
foreach(target IN ITEMS sdk_entry_tests sdk_empty_entry_tests)
    add_qemu_test(${target}
        NO_USER
        NO_PORT_LIB
        sdk_entry_tests.c
        "${PROJECT_SOURCE_DIR}/sdk/portable/${PLATFORM}/crt0.S"
    )
    target_compile_definitions(${target} PRIVATE
        $<$<COMPILE_LANGUAGE:ASM>:main=Example_Main>
    )
    target_link_options(${target} PRIVATE
        "-Wl,--defsym=__data_load_start__=sdk_rom"
        "-Wl,--defsym=__data_start__=sdk_ram+4"
        "-Wl,--defsym=__bss_start__=sdk_ram+20"
    )
endforeach()
target_link_options(sdk_entry_tests PRIVATE
    "-Wl,--defsym=__data_end__=sdk_ram+16"
    "-Wl,--defsym=__bss_end__=sdk_ram+36"
)
target_link_options(sdk_empty_entry_tests PRIVATE
    "-Wl,--defsym=__data_end__=sdk_ram+4"
    "-Wl,--defsym=__bss_end__=sdk_ram+20"
)
target_compile_definitions(sdk_empty_entry_tests PRIVATE EMPTY_SECTIONS)

add_qemu_test(task_tests
    task_tests.c
    hardware/qemu_port.c
    "${PROJECT_SOURCE_DIR}/kernel/critical.c"
    "${PROJECT_SOURCE_DIR}/kernel/task.c"
    "${PROJECT_SOURCE_DIR}/kernel/sync.c"
)
target_compile_definitions(task_tests
PRIVATE
    ENERGOS_QEMU
)

add_qemu_test(sync_tests
    NO_PORT_LIB
    NO_USER
    sync_tests.c
    "${PROJECT_SOURCE_DIR}/kernel/critical.c"
    "${PROJECT_SOURCE_DIR}/kernel/sync.c"
    "${PROJECT_SOURCE_DIR}/kernel/task.c"
    "${PROJECT_SOURCE_DIR}/portable/stm32f411re/context_switch.S"
    "${PROJECT_SOURCE_DIR}/portable/stm32f411re/mpu.c"
    "${PROJECT_SOURCE_DIR}/portable/stm32f411re/task.c"
    hardware/stm32f411re/sync_startup.S
)
# The test linker script only defines the text-region symbols; MPU region
# setup code also references the user RAM base, but the tests never enable the
# MPU.
target_link_options(sync_tests PRIVATE
    "-Wl,--defsym=__user_ram_start=0x20010000"
)

add_qemu_test(user_syscall_tests
    user_syscall_tests.c
)

add_qemu_test(syscall_handler_tests
    NO_USER
    syscall_handler_tests.c
    "${PROJECT_SOURCE_DIR}/kernel/syscall.c"
)
target_include_directories(syscall_handler_tests
PRIVATE
    "${PROJECT_SOURCE_DIR}/middleware"
)

add_qemu_test(slab_tests
    slab_tests.c
    "${PROJECT_SOURCE_DIR}/util/slab.c"
)

add_qemu_test(ring_buffer_tests
    ring_buffer_tests.c
)

add_qemu_test(util_tests
    util_tests.c
    "${PROJECT_SOURCE_DIR}/util/util.c"
)

add_qemu_test(enx_loader_tests
    NO_USER
    NO_PORT_LIB
    enx_loader_tests.c
    "${PROJECT_SOURCE_DIR}/kernel/executable.c"
)
target_compile_definitions(enx_loader_tests PRIVATE
    $<TARGET_PROPERTY:PORT_LIB,INTERFACE_COMPILE_DEFINITIONS>
)

add_qemu_test(fd_tests
    NO_USER
    fd_tests.c
    "${PROJECT_SOURCE_DIR}/kernel/fd.c"
)
target_include_directories(fd_tests
PRIVATE
    "${PROJECT_SOURCE_DIR}/middleware"
)

add_qemu_test(fs_tests
    fs_tests.c
    "${PROJECT_SOURCE_DIR}/middleware/fs_lfs.c"
)
target_include_directories(fs_tests
PRIVATE
    "${PROJECT_SOURCE_DIR}/middleware"
    "${PROJECT_SOURCE_DIR}/third_party"
)
target_link_libraries(fs_tests
PRIVATE
    LFS
)

add_subdirectory(hardware)
