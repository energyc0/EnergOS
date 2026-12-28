add_executable(${FIRMWARE_NAME}.elf
    ${FIRMWARE_NAME}.c
    syscall.c
    task.c
    reaper.c
    uart_queue.c
    executable.c
    file_rx_tx.c
    sync.c
    critical.c
    fd.c
    resource_manager.c
)

find_program(READELF_EXECUTABLE arm-none-eabi-readelf REQUIRED)
find_program(ASSEMBLER_EXECUTABLE arm-none-eabi-as REQUIRED)
find_program(PYTHON3_EXECUTABLE python3 REQUIRED)

# Force every exported API symbol into the final image. Without this the
# linker is free to drop functions that the firmware itself does not call.
file(STRINGS "${USER_DIR}/api_exports.txt" USER_API_EXPORTS
    REGEX "^[A-Za-z_]")
file(STRINGS "${KERNEL_DIR}/api_exports.txt" KERNEL_API_EXPORTS
    REGEX "^[A-Za-z_]")
foreach(symbol IN LISTS USER_API_EXPORTS KERNEL_API_EXPORTS)
    string(STRIP "${symbol}" symbol)
    list(APPEND API_FORCE_UNDEFINED "-Wl,-u,${symbol}")
endforeach()

# use "-Wl,--orphan-handling=warn" to warn about orphan sections,
# or  "-Wl,--orphan-handling=place" to place them at the end of the output file
target_link_options(${FIRMWARE_NAME}.elf
PRIVATE
    "-Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/${FIRMWARE_NAME}.map"
    "-Wl,--orphan-handling=place"
    "-T${LINKER_SCRIPT}"
    ${API_FORCE_UNDEFINED}
)

target_include_directories(${FIRMWARE_NAME}.elf
PRIVATE
    ${PROJECT_SOURCE_DIR}
)

target_link_libraries(${FIRMWARE_NAME}.elf
PRIVATE
    APPS
    MIDDLEWARE
    USER
    PORT_LIB
    MONOLITH_LINK_FLAGS
)

add_custom_command(
    TARGET ${FIRMWARE_NAME}.elf
    POST_BUILD
    COMMAND ${OBJCOPY} -O binary ${FIRMWARE_NAME}.elf ${FIRMWARE_NAME}.bin
    COMMAND ${PYTHON3_EXECUTABLE}
        ${PROJECT_SOURCE_DIR}/scripts/gen_export_symbols.py
        --readelf ${READELF_EXECUTABLE}
        --assembler ${ASSEMBLER_EXECUTABLE}
        --elf $<TARGET_FILE:${FIRMWARE_NAME}.elf>
        --symbols ${USER_DIR}/api_exports.txt
        --require-section .shared_text
        --output ${GENERATED_DIR}/user_api_symbols.o
    COMMAND ${PYTHON3_EXECUTABLE}
        ${PROJECT_SOURCE_DIR}/scripts/gen_export_symbols.py
        --readelf ${READELF_EXECUTABLE}
        --assembler ${ASSEMBLER_EXECUTABLE}
        --elf $<TARGET_FILE:${FIRMWARE_NAME}.elf>
        --symbols ${KERNEL_DIR}/api_exports.txt
        --output ${GENERATED_DIR}/kernel_api_symbols.o
    COMMENT "Generating API symbol objects"
)

add_custom_target(flash
    COMMAND
        ${OPENOCD_EXECUTABLE}
        -f ${OPENOCD_INTERFACE}
        -f ${OPENOCD_TARGET}
        -c "program ${FIRMWARE_NAME}.elf verify reset exit"
    DEPENDS
        ${FIRMWARE_NAME}.elf
)

add_custom_target(gdb
    COMMAND
        ${GDB_EXECUTABLE}
        -ex "target extended-remote :3333"
        -ex "monitor reset halt"
        -ex "load"
        -ex "break Reset_Handler"
        ${FIRMWARE_NAME}.elf
)
