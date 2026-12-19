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

target_link_options(USER
PUBLIC
    # Keep the public resource-manager API in the shared region even if the
    # monolithic firmware itself does not call it yet.
    "-Wl,-u,RM_Acquire"
    "-Wl,-u,RM_Release"
    "-Wl,-u,RM_GPIO_Configure"
    "-Wl,-u,RM_GPIO_Write"
    "-Wl,-u,RM_GPIO_Read"
)
