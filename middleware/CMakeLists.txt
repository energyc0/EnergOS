add_library(MIDDLEWARE STATIC
    ${PLATFORM_DIR}/lfs_port.c
    fs_lfs.c
)

target_include_directories(MIDDLEWARE
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(MIDDLEWARE
    PUBLIC
        LFS
        PORT_LIB
)