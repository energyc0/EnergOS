set(LOADABLE_PROGRAM_SOURCES
    ${ENERGOS_ROOT}/loadable/example.c
    ${CMAKE_CURRENT_LIST_DIR}/crt0.S
    ${ENERGOS_ROOT}/user/io.c
    ${ENERGOS_ROOT}/user/syscall.c
    ${ENERGOS_ROOT}/portable/${PLATFORM}/syscall.c
    ${ENERGOS_ROOT}/util/util.c
)

foreach(SLOT_NAME IN LISTS ENERGOS_LOADABLE_SLOTS)
    energos_memory_map_get_slot(${SLOT_NAME}
        SLOT_TEXT_BASE SLOT_TEXT_SIZE SLOT_DATA_BASE SLOT_DATA_SIZE)

    set(SLOT_LINKER_SCRIPT
        ${CMAKE_CURRENT_BINARY_DIR}/${SLOT_NAME}_linker.ld)

    configure_file(
        ${CMAKE_CURRENT_LIST_DIR}/stm32f411re.ld.in
        ${SLOT_LINKER_SCRIPT}
        @ONLY
    )

    add_executable(${SLOT_NAME}_app ${LOADABLE_PROGRAM_SOURCES})

    target_include_directories(${SLOT_NAME}_app
    PRIVATE
        ${ENERGOS_ROOT}
        ${ENERGOS_ROOT}/portable
        ${ENERGOS_ROOT}/portable/${PLATFORM}
        ${ENERGOS_ROOT}/util
    )

    target_link_options(${SLOT_NAME}_app
    PRIVATE
        -T${SLOT_LINKER_SCRIPT}
        -nostartfiles
        -Wl,--gc-sections
    )

    add_custom_command(TARGET ${SLOT_NAME}_app POST_BUILD
        COMMAND ${OBJCOPY} -O binary
                $<TARGET_FILE:${SLOT_NAME}_app>
                $<TARGET_FILE_DIR:${SLOT_NAME}_app>/${SLOT_NAME}.bin
        COMMENT "Producing ${SLOT_NAME}.bin for fixed slot ${SLOT_NAME}"
    )
endforeach()
