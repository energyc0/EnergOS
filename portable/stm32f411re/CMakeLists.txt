include(${CMAKE_CURRENT_LIST_DIR}/memory_map.cmake)

if(NOT GENERATED_DIR)
    set(GENERATED_DIR ${CMAKE_BINARY_DIR}/generated)
endif()
file(MAKE_DIRECTORY ${GENERATED_DIR})

set(LINKER_SCRIPT_TEMPLATE ${CMAKE_CURRENT_LIST_DIR}/${PLATFORM}.ld)
set(LINKER_SCRIPT ${GENERATED_DIR}/${PLATFORM}.ld)
configure_file(${LINKER_SCRIPT_TEMPLATE} ${LINKER_SCRIPT} @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    ${LINKER_SCRIPT_TEMPLATE}
    ${CMAKE_CURRENT_LIST_DIR}/memory_map.cmake
)
set(LINKER_SCRIPT "${LINKER_SCRIPT}" PARENT_SCOPE)

add_library(PORT_LIB
    context_switch.S
    flash.c
    irq.c
    rm_gpio.c
    startup.c
    task.c
    timer.c
    uart.c
    w25q64.c
    mpu.c
)

add_library(LFS_PORT
    lfs_port.c
)

add_library(SYSCALL_ABI STATIC
    syscall.c
)

target_compile_definitions(PORT_LIB INTERFACE
    RAMFUNC_KERNEL_BASE=${ENERGOS_RAMFUNC_KERNEL_BASE}U
    RAMFUNC_KERNEL_SIZE=${ENERGOS_RAMFUNC_KERNEL_SIZE}U
    LOADABLE_MIN_STACK_SIZE=${ENERGOS_LOADABLE_MIN_STACK_SIZE}U
)

target_include_directories(PORT_LIB
PUBLIC
    ${CMAKE_CURRENT_LIST_DIR}
    ${PORT_DIR}
PRIVATE
    ${KERNEL_DIR}
# For memory_map.h
    ${GENERATED_DIR}
)

target_include_directories(HAL
PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}
)

target_include_directories(SYSCALL_ABI
PUBLIC
    ${PROJECT_SOURCE_DIR}
PRIVATE
    ${PORT_DIR}
)

target_include_directories(LFS_PORT
PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PORT_DIR}
    ${MIDDLEWARE_DIR}
    ${THIRD_PARTY_DIR}
    ${CMAKE_CURRENT_LIST_DIR}
)

target_link_libraries(PORT_LIB
PRIVATE
    SYSCALL_ABI
    HAL
    UTILITY
)

target_link_libraries(LFS_PORT
PRIVATE
    PORT_LIB
    HAL
    LFS
    PLATFORM_CONFIG
    THIRD_PARTY_HEADERS
    UTILITY
    MONOLITH_LINK_FLAGS
)

add_custom_target(debug_server
    COMMAND
        ${OPENOCD_EXECUTABLE}
        -f ${OPENOCD_INTERFACE}
        -f ${OPENOCD_TARGET}
)


