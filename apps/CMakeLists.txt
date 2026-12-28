add_library(APPS
    bad_task.c
    file_opener.c
    printer.c
    shell.c
    executer.c
)

target_link_libraries(APPS
PRIVATE
    USER
    MONOLITH_LINK_FLAGS
)
