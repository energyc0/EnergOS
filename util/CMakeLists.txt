add_library(UTILITY STATIC
    util.c
    slab.c
    ring_buffer.c
    crc32.c
)

target_include_directories(UTILITY
PUBLIC
    ${PROJECT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}
)
