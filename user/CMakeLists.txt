add_library(USER
    io.c
    resource_manager.c
    sync.c
    syscall.c
)

target_include_directories(USER
PUBLIC
    ${PROJECT_SOURCE_DIR}
)

target_link_libraries(USER
PUBLIC
    UTILITY
PRIVATE
    SYSCALL_ABI
    MONOLITH_LINK_FLAGS
)
