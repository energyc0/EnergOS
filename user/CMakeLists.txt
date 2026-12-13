add_library(USER
file_opener.c
io.c
printer.c
bad_task.c
shell.c
sync.c
syscall.c
)

target_include_directories(USER PUBLIC ${PROJECT_SOURCE_DIR})
target_link_libraries(USER PUBLIC UTILITY PLATFORM_CONFIG)