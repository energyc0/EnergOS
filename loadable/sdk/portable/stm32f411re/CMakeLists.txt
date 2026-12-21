set(LOADABLE_PROGRAM_SOURCES
    ${ENERGOS_ROOT}/loadable/example.c
    ${CMAKE_CURRENT_LIST_DIR}/crt0.S
)

find_program(PYTHON3_EXECUTABLE python3 REQUIRED)
find_program(READELF_EXECUTABLE arm-none-eabi-readelf REQUIRED)

set(LOADABLE_SYMBOL_OPTIONS
    "-Wl,--just-symbols=${USER_API_SYMBOLS}")
set(LOADABLE_CHECK_SYMBOL_ARGS
    --symbols ${ENERGOS_ROOT}/user/api_exports.txt)
set(LOADABLE_REQUIRED_SYMBOL_FILES "${USER_API_SYMBOLS}")

if(LOADABLE_PRIVILEGE STREQUAL "USER")
    set(LOADABLE_PRIVILEGE_DEFINE "ENERGOS_UNPRIVILEGED_APP=1")
    set(LOADABLE_INCLUDE_DIRS
        ${ENERGOS_PUBLIC_INCLUDE_DIR}
    )
elseif(LOADABLE_PRIVILEGE STREQUAL "PRIV")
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
    message(FATAL_ERROR "LOADABLE_PRIVILEGE must be USER or PRIV")
endif()

foreach(symbol_file IN LISTS LOADABLE_REQUIRED_SYMBOL_FILES)
    if(NOT EXISTS "${symbol_file}")
        message(FATAL_ERROR
            "Loadable API symbol file not found: ${symbol_file}\n"
            "Build the firmware first or pass the generated symbol file path.")
    endif()
endforeach()

foreach(SLOT_NAME IN LISTS ENERGOS_LOADABLE_SLOTS)
    energos_memory_map_get_slot(${SLOT_NAME}
        SLOT_TEXT_BASE SLOT_TEXT_SIZE SLOT_DATA_BASE SLOT_DATA_SIZE)

    set(SLOT_LINKER_SCRIPT
        ${CMAKE_CURRENT_BINARY_DIR}/${SLOT_NAME}_linker.ld)

    configure_file(
        ${CMAKE_CURRENT_LIST_DIR}/stm32f411re.ld
        ${SLOT_LINKER_SCRIPT}
        @ONLY
    )

    add_executable(${SLOT_NAME}_app ${LOADABLE_PROGRAM_SOURCES})

    target_include_directories(${SLOT_NAME}_app
    PRIVATE
        ${LOADABLE_INCLUDE_DIRS}
    )

    target_compile_definitions(${SLOT_NAME}_app
    PRIVATE
        ${LOADABLE_PRIVILEGE_DEFINE}
    )

    target_link_options(${SLOT_NAME}_app
    PRIVATE
        -T${SLOT_LINKER_SCRIPT}
        ${LOADABLE_SYMBOL_OPTIONS}
        -nostartfiles
        -Wl,--gc-sections
        -Wl,--no-undefined
    )

    if(DEFINED TOOLCHAIN_RUNTIME_LIBRARY AND TOOLCHAIN_RUNTIME_LIBRARY)
        target_link_libraries(${SLOT_NAME}_app
        PRIVATE
            ${TOOLCHAIN_RUNTIME_LIBRARY}
        )
    endif()

    add_custom_command(TARGET ${SLOT_NAME}_app POST_BUILD
        COMMAND ${PYTHON3_EXECUTABLE}
                ${ENERGOS_ROOT}/scripts/check_loadable.py
                --readelf ${READELF_EXECUTABLE}
                --elf $<TARGET_FILE:${SLOT_NAME}_app>
                ${LOADABLE_CHECK_SYMBOL_ARGS}
        COMMAND ${OBJCOPY} -O binary
                $<TARGET_FILE:${SLOT_NAME}_app>
                $<TARGET_FILE_DIR:${SLOT_NAME}_app>/${SLOT_NAME}.bin
        COMMENT "Producing ${SLOT_NAME}.bin for fixed slot ${SLOT_NAME}"
    )
endforeach()
