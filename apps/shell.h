#ifndef SHELL_H
#define SHELL_H

#define SHELL_PROMPT "> "
#define SHELL_MAX_LINE 128u
#define SHELL_MAX_ARGS 16u
#define SHELL_MAX_TASKS 16

void Shell_Start(void *param);

#endif