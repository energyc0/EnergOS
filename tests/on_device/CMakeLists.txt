# The parent tests directory is only enabled for BUILD_TESTING.
set(firmware ${FIRMWARE_NAME}.elf)
target_compile_definitions(PORT_LIB PRIVATE BUILD_TESTING)
target_sources(${firmware} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/runner.c
    ${PROJECT_SOURCE_DIR}/kernel/executable.c)
option(TEST_EXECUTE_USER0 "Erase USER0 and execute a test ENX on each boot" OFF)
if(TEST_EXECUTE_USER0)
    message(WARNING "This test firmware overwrites USER0 on every boot")
    target_compile_definitions(${firmware} PRIVATE TEST_EXECUTE_USER0)
    target_compile_definitions(APPS PRIVATE TEST_EXECUTE_USER0)
    target_link_options(${firmware} PRIVATE "-Wl,--wrap=Kernel_Exit")
endif()
target_link_options(${firmware} PRIVATE
    "-Wl,--wrap=Flash_Erase_From_Ram"
    "-Wl,--wrap=Flash_Program_From_Ram")
target_include_directories(${firmware} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${GENERATED_DIR} ${PROJECT_SOURCE_DIR}/third_party)
target_sources(APPS PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/user_tests.c
    ${CMAKE_CURRENT_SOURCE_DIR}/probes.S)
target_include_directories(APPS PRIVATE ${PORT_DIR} ${PLATFORM_DIR} ${GENERATED_DIR})

# Share the assertions with QEMU, but keep the QEMU entry points and
# semihosting implementation out of the board image.
foreach(suite IN ITEMS slab ring_buffer util fs)
    set(source "${TESTS_DIR}/${suite}_tests.c")
    target_sources(${firmware} PRIVATE "${source}")
    set_source_files_properties("${source}" TARGET_DIRECTORY ${firmware}
        PROPERTIES COMPILE_DEFINITIONS "main=device_${suite}_tests;ENERGOS_DEVICE_TEST")
endforeach()
target_link_libraries(${firmware} PRIVATE HAL LFS)
