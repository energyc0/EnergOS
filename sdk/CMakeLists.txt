message(STATUS "Toolchain file: ${CMAKE_TOOLCHAIN_FILE}")
if (NOT EXISTS ${CMAKE_TOOLCHAIN_FILE}) 
    message(FATAL_ERROR "${CMAKE_TOOLCHAIN_FILE} does not exist")
endif()

message(STATUS "Platform: ${PLATFORM}")
message(STATUS "Build type: ${CMAKE_BUILD_TYPE}")
message(STATUS "Compiler: ${CMAKE_C_COMPILER}")
message(STATUS "System processor: ${CMAKE_SYSTEM_PROCESSOR}")

if(NOT PLATFORM)
    message(FATAL_ERROR "PLATFORM variable is not set.")
endif()

set(ENERGOS_ROOT ${CMAKE_CURRENT_LIST_DIR}/..
    CACHE INTERNAL "EnergOS source root")

set(PORT_DIR ${ENERGOS_ROOT}/portable)

set(PLATFORM_DIR ${PORT_DIR}/${PLATFORM}
    CACHE INTERNAL "Platform directory")

set(GENERATED_DIR ${CMAKE_BINARY_DIR}/generated
    CACHE INTERNAL "Generated files directory")

if(NOT USER_API_SYMBOLS)
    set(USER_API_SYMBOLS
        ${ENERGOS_ROOT}/build/generated/user_api_symbols.o
        CACHE INTERNAL "User API symbols file")
endif()

if(NOT KERNEL_API_SYMBOLS)
    set(KERNEL_API_SYMBOLS
        ${ENERGOS_ROOT}/build/generated/kernel_api_symbols.o
        CACHE INTERNAL "Kernel API symbols file")
endif()

set(ENERGOS_PUBLIC_INCLUDE_DIR ${GENERATED_DIR}/public_include
    CACHE INTERNAL "Staged public include dir")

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

add_subdirectory(portable/${PLATFORM})
