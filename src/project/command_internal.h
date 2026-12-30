/* Running a developer's own program, git or gh, and reading what it said: what the
 * version-control backends and the forges share. */
#ifndef TB_PROJECT_COMMAND_INTERNAL_H
#define TB_PROJECT_COMMAND_INTERNAL_H

#include "badger/process.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Runs a program with `arguments` in `directory`, keeping its output, with the
 * process's environment, or `environment` when it is not NULL. It is given nothing to
 * read. Whether it ended with 0. */
bool tb_project_command_run(const char *program, const char *directory,
                            const char *const *arguments, size_t count,
                            const char *const *environment, size_t environment_count,
                            uint32_t timeout, tb_process_outcome *outcome);

/* The first line of what it wrote, into `buffer`; false when it is empty, or longer
 * than there is room for. */
bool tb_project_command_first_line(const tb_process_outcome *outcome, char *buffer,
                                   size_t capacity);

/* What it wrote to standard error, on one line for a message: each run of line breaks a
 * "; ", and none at either end. False when it wrote nothing. */
bool tb_project_command_one_line(const tb_process_outcome *outcome, char *buffer, size_t capacity);

#endif
