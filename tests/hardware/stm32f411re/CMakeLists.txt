add_qemu_test(port_tests
  NO_USER
  "${CMAKE_CURRENT_SOURCE_DIR}/port_tests.c"
  "${PROJECT_SOURCE_DIR}/portable/${PLATFORM}/irq.c"
  "${PROJECT_SOURCE_DIR}/portable/${PLATFORM}/task.c"
)
target_include_directories(port_tests PRIVATE "${GENERATED_DIR}")
target_link_options(port_tests PRIVATE
  "-Wl,--defsym=__user_ram_start=0x20010000"
)

add_qemu_test(stm32_svc_register_tests
  "${CMAKE_CURRENT_SOURCE_DIR}/stm32_svc_register_tests.c"
  "${PROJECT_SOURCE_DIR}/portable/${PLATFORM}/irq.c"
)