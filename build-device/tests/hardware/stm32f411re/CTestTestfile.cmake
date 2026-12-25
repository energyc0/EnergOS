# CMake generated Testfile for 
# Source directory: /home/energyc0/programming/EnergOS/tests/hardware/stm32f411re
# Build directory: /home/energyc0/programming/EnergOS/build-device/tests/hardware/stm32f411re
# 
# This file includes the relevant testing commands required for 
# testing this directory and lists subdirectories to be tested as well.
add_test([=[port_tests]=] "/usr/bin/qemu-system-arm" "-machine" "netduinoplus2" "-cpu" "cortex-m4" "-display" "none" "-serial" "none" "-monitor" "none" "-semihosting-config" "enable=on,target=native" "-kernel" "/home/energyc0/programming/EnergOS/build-device/tests/hardware/stm32f411re/port_tests")
set_tests_properties([=[port_tests]=] PROPERTIES  _BACKTRACE_TRIPLES "/home/energyc0/programming/EnergOS/tests/CMakeLists.txt;73;add_test;/home/energyc0/programming/EnergOS/tests/hardware/stm32f411re/CMakeLists.txt;1;add_qemu_test;/home/energyc0/programming/EnergOS/tests/hardware/stm32f411re/CMakeLists.txt;0;")
add_test([=[stm32_svc_register_tests]=] "/usr/bin/qemu-system-arm" "-machine" "netduinoplus2" "-cpu" "cortex-m4" "-display" "none" "-serial" "none" "-monitor" "none" "-semihosting-config" "enable=on,target=native" "-kernel" "/home/energyc0/programming/EnergOS/build-device/tests/hardware/stm32f411re/stm32_svc_register_tests")
set_tests_properties([=[stm32_svc_register_tests]=] PROPERTIES  _BACKTRACE_TRIPLES "/home/energyc0/programming/EnergOS/tests/CMakeLists.txt;73;add_test;/home/energyc0/programming/EnergOS/tests/hardware/stm32f411re/CMakeLists.txt;12;add_qemu_test;/home/energyc0/programming/EnergOS/tests/hardware/stm32f411re/CMakeLists.txt;0;")
