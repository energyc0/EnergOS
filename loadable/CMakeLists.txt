cmake_minimum_required(VERSION 3.31)
project(EnergOSLoadable C ASM)

message(STATUS "Toolchain file: ${CMAKE_TOOLCHAIN_FILE}")
message(STATUS "Platform: ${PLATFORM}")
message(STATUS "Build type: ${CMAKE_BUILD_TYPE}")
message(STATUS "Compiler: ${CMAKE_C_COMPILER}")
message(STATUS "System processor: ${CMAKE_SYSTEM_PROCESSOR}")

if(NOT PLATFORM)
    message(FATAL_ERROR "PLATFORM variable is not set.")
endif()

set(ENERGOS_ROOT ${CMAKE_CURRENT_LIST_DIR}/..)
set(PORT_DIR ${ENERGOS_ROOT}/portable)
set(PLATFORM_DIR ${PORT_DIR}/${PLATFORM})
set(ENERGOS_GENERATED_DIR ${CMAKE_BINARY_DIR}/generated)

include(${PLATFORM_DIR}/memory_map.cmake)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    ${PLATFORM_DIR}/memory_map.cmake)

if(NOT OBJCOPY)
    find_program(OBJCOPY arm-none-eabi-objcopy)
endif()

add_compile_options(
    -Wall
    -Wextra
    -Werror
    -Wunused-result
    -Wno-main
    -O0
    -ffunction-sections
    -fdata-sections
    -fno-pic
    -fno-pie
    -ffreestanding
)

add_link_options(-nostdlib)

add_subdirectory(sdk)
