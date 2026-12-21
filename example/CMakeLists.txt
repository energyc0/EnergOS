cmake_minimum_required(VERSION 3.31)
project(example C ASM)

add_executable(example.elf
    example.c
)

add_subdirectory(
    ${CMAKE_CURRENT_LIST_DIR}/../sdk
    ${CMAKE_BINARY_DIR}/sdk
)

energos_add_loadable_program(example.elf USER USER0)
