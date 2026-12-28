find_program(PYTHON3_EXECUTABLE python3 REQUIRED)
find_program(READELF_EXECUTABLE arm-none-eabi-readelf REQUIRED)

function(energos_add_loadable_program target privilege slot)
    include(${PLATFORM_DIR}/memory_map.cmake)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        ${PLATFORM_DIR}/memory_map.cmake)

    set(LOADABLE_PROGRAM_SOURCES
    ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/crt0.S
    )

    set(LOADABLE_SYMBOL_OPTIONS
        "-Wl,--just-symbols=${USER_API_SYMBOLS}")
    set(LOADABLE_CHECK_SYMBOL_ARGS
        --symbols ${ENERGOS_ROOT}/user/api_exports.txt)
    set(LOADABLE_REQUIRED_SYMBOL_FILES "${USER_API_SYMBOLS}")

    foreach(symbol_file IN LISTS LOADABLE_REQUIRED_SYMBOL_FILES)
        if(NOT EXISTS "${symbol_file}")
            message(FATAL_ERROR
                "Loadable API symbol file not found: ${symbol_file}\n"
                "Build the firmware first or pass the generated symbol file path.")
        endif()
    endforeach()

    if (NOT target)
        message(FATAL_ERROR 
        "target variable is not set.
        It must be set before entering this CMakeLists.txt.
        target is an executable target which defines your application.")
    endif()

    if(privilege STREQUAL "USER")
        set(LOADABLE_PRIVILEGE_DEFINE "ENERGOS_UNPRIVILEGED_APP=1")
        set(LOADABLE_INCLUDE_DIRS
            ${ENERGOS_PUBLIC_INCLUDE_DIR}
        )
    elseif(privilege STREQUAL "PRIV")
        set(LOADABLE_PRIVILEGE_DEFINE "ENERGOS_PRIVILEGED_APP=1")
        set(LOADABLE_INCLUDE_DIRS
            ${ENERGOS_ROOT}
            ${ENERGOS_ROOT}/kernel
            ${ENERGOS_ROOT}/middleware
            ${ENERGOS_ROOT}/portable
            ${ENERGOS_ROOT}/portable/${PLATFORM}
            ${ENERGOS_ROOT}/util
            ${ENERGOS_ROOT}/third_party
            ${ENERGOS_ROOT}/third_party/LittleFS
            ${ENERGOS_ROOT}/third_party/STM32CubeF4/Drivers/CMSIS/Device/ST/STM32F4xx/Include
            ${ENERGOS_ROOT}/third_party/STM32CubeF4/Drivers/CMSIS/Core/Include
            ${ENERGOS_ROOT}/third_party/STM32CubeF4/Drivers/STM32F4xx_HAL_Driver/Inc
            ${ENERGOS_ROOT}/third_party/STM32CubeF4/Drivers/BSP/STM32F4xx_Nucleo_32
        )
        list(APPEND LOADABLE_SYMBOL_OPTIONS
            "-Wl,--just-symbols=${KERNEL_API_SYMBOLS}")
        list(APPEND LOADABLE_CHECK_SYMBOL_ARGS
            --symbols ${ENERGOS_ROOT}/kernel/api_exports.txt)
        list(APPEND LOADABLE_REQUIRED_SYMBOL_FILES
            ${KERNEL_API_SYMBOLS})
    else()
        message(FATAL_ERROR "privilege must be USER or PRIV")
    endif()

    if (NOT slot)
        message(FATAL_ERROR
        "slot variable is not set.
        This variable indicates the memory slot for user application.
        You can see the variable ENERGOS_LOADABLE_SLOTS in portable/${PLATFORM}/memory_map.cmake
        which defines possible variants.")
    endif()

    energos_memory_map_get_slot(${slot}
        SLOT_TEXT_BASE SLOT_TEXT_SIZE SLOT_DATA_BASE SLOT_DATA_SIZE)
    set(SLOT_LINKER_SCRIPT
        ${CMAKE_CURRENT_BINARY_DIR}/${slot}_linker.ld)

    configure_file(
        ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/stm32f411re.ld
        ${SLOT_LINKER_SCRIPT}
        @ONLY
    )

    set(SLOT_LIB "${slot}_SLOT_LIB")
    add_library(${SLOT_LIB} ${LOADABLE_PROGRAM_SOURCES})
    target_compile_options(${SLOT_LIB} PUBLIC -Os)
    target_include_directories(${SLOT_LIB}
    PUBLIC
        ${LOADABLE_INCLUDE_DIRS}
    )

    target_compile_definitions(${SLOT_LIB}
    PUBLIC
        ${LOADABLE_PRIVILEGE_DEFINE}
    )

    target_link_options(${SLOT_LIB}
    PUBLIC
        -T${SLOT_LINKER_SCRIPT}
        ${LOADABLE_SYMBOL_OPTIONS}
        -nostartfiles
        -Wl,--gc-sections
        -Wl,--no-undefined
    )

    if(DEFINED TOOLCHAIN_RUNTIME_LIBRARY AND TOOLCHAIN_RUNTIME_LIBRARY)
        target_link_libraries(${SLOT_LIB}
        PUBLIC
            ${TOOLCHAIN_RUNTIME_LIBRARY}
        )
    endif()

    target_link_libraries(${target} ${SLOT_LIB})

    set(ENX_PACKER "${ENERGOS_ROOT}/scripts/pack_enx.py")
    string(REGEX REPLACE "[.]elf$" "" ENX_NAME "${target}")
    set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS "${ENX_PACKER}")

    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${PYTHON3_EXECUTABLE}
                ${ENERGOS_ROOT}/scripts/check_loadable.py
                --readelf ${READELF_EXECUTABLE}
                --elf $<TARGET_FILE:${target}>
                ${LOADABLE_CHECK_SYMBOL_ARGS}
        COMMAND ${OBJCOPY} -O binary
                $<TARGET_FILE:${target}>
                $<TARGET_FILE_DIR:${target}>/${target}.bin
        COMMAND ${PYTHON3_EXECUTABLE} "${ENX_PACKER}"
                --readelf ${READELF_EXECUTABLE}
                --elf $<TARGET_FILE:${target}>
                --binary $<TARGET_FILE_DIR:${target}>/${target}.bin
                --output $<TARGET_FILE_DIR:${target}>/${ENX_NAME}.enx
                --privilege ${privilege}
        COMMENT "Producing BIN and ENX images for fixed slot ${slot}"
        VERBATIM
    )
endfunction()
