# The parent tests directory is only enabled for BUILD_TESTING.
set(firmware ${FIRMWARE_NAME}.elf)
target_compile_definitions(PORT_LIB PRIVATE BUILD_TESTING)
target_sources(${firmware} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/runner.c)
target_include_directories(${firmware} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${GENERATED_DIR} ${PROJECT_SOURCE_DIR}/third_party)
target_sources(APPS PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/user_tests.c)
target_include_directories(APPS PRIVATE ${PLATFORM_DIR})

# Share the assertions with QEMU, but keep the QEMU entry points and
# semihosting implementation out of the board image.
foreach(suite IN ITEMS slab ring_buffer util fs)
    set(source "${TESTS_DIR}/${suite}_tests.c")
    target_sources(${firmware} PRIVATE "${source}")
    set_source_files_properties("${source}" TARGET_DIRECTORY ${firmware}
        PROPERTIES COMPILE_DEFINITIONS "main=device_${suite}_tests;ENERGOS_DEVICE_TEST"
                   COMPILE_OPTIONS "-Os")
endforeach()
set_source_files_properties(runner.c TARGET_DIRECTORY ${firmware}
    PROPERTIES COMPILE_OPTIONS "-Os")
target_link_libraries(${firmware} PRIVATE HAL LFS)
# Fit the RAM-backed filesystem suite into the 64 KiB kernel flash region.
target_compile_options(LFS PRIVATE -Os)
