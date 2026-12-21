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
set(GENERATED_DIR ${CMAKE_BINARY_DIR}/generated)

set(LOADABLE_PRIVILEGE "USER" CACHE STRING
    "Privilege level of the built loadable programs: USER or PRIV")
set_property(CACHE LOADABLE_PRIVILEGE PROPERTY STRINGS USER PRIV)

if(NOT USER_API_SYMBOLS)
    set(USER_API_SYMBOLS
        ${ENERGOS_ROOT}/build/generated/user_api_symbols.o)
endif()
if(NOT KERNEL_API_SYMBOLS)
    set(KERNEL_API_SYMBOLS
        ${ENERGOS_ROOT}/build/generated/kernel_api_symbols.o)
endif()

# Stage only the public shared headers (user/ and util/) for unprivileged
# loadable programs. Privileged programs still get the full source tree.
set(ENERGOS_PUBLIC_INCLUDE_DIR ${GENERATED_DIR}/public_include)
file(MAKE_DIRECTORY
    ${ENERGOS_PUBLIC_INCLUDE_DIR}/user
    ${ENERGOS_PUBLIC_INCLUDE_DIR}/util)
foreach(public_dir user util)
    file(GLOB public_headers CONFIGURE_DEPENDS
        "${ENERGOS_ROOT}/${public_dir}/*.h")
    foreach(header IN LISTS public_headers)
        get_filename_component(header_name "${header}" NAME)
        configure_file("${header}"
            "${ENERGOS_PUBLIC_INCLUDE_DIR}/${public_dir}/${header_name}"
            COPYONLY)
    endforeach()
endforeach()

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
