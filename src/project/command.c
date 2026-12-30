/* Running git or gh as a child process, and reading what it said. */
#include "command_internal.h"

#include "badger/fmt.h"
#include "badger/str.h"

bool tb_project_command_run(const char *program, const char *directory,
                            const char *const *arguments, size_t count,
                            const char *const *environment, size_t environment_count,
                            uint32_t timeout, tb_process_outcome *outcome)
{
    tb_process_command command = TB_PROCESS_COMMAND_INIT;

    command.program = program;
    command.arguments = arguments;
    command.argument_count = count;
    command.directory = directory;
    command.environment = environment;
    command.environment_count = environment_count;
    command.input = TB_PROCESS_PIPE_NULL;
    command.output = TB_PROCESS_PIPE_CAPTURE;
    command.error = TB_PROCESS_PIPE_CAPTURE;
    command.timeout_milliseconds = timeout;
    return tb_process_run(&command, outcome) == TB_PROCESS_EXITED && outcome->exit_code == 0;
}

bool tb_project_command_first_line(const tb_process_outcome *outcome, char *buffer, size_t capacity)
{
    size_t length = 0;

    if (outcome->output == NULL)
    {
        return false;
    }
    length = tb_str_find_any(outcome->output, 0, TB_STR_END, "\r\n");
    if (length == TB_STR_NOT_FOUND)
    {
        length = outcome->output_length;
    }
    if (length == 0 || length >= capacity)
    {
        return false;
    }
    (void)tb_fmt_buffer(buffer, capacity, "%.*s", (int)length, outcome->output);
    return true;
}

bool tb_project_command_one_line(const tb_process_outcome *outcome, char *buffer, size_t capacity)
{
    static const char breaks[] = "\r\n";
    size_t used = 0;
    size_t begin = 0;

    if (outcome->error == NULL || capacity == 0)
    {
        return false;
    }
    buffer[0] = '\0';
    while (begin < outcome->error_length)
    {
        begin += tb_str_span(outcome->error, begin, outcome->error_length, breaks);
        if (begin >= outcome->error_length)
        {
            break;
        }
        size_t end = tb_str_find_any(outcome->error, begin, outcome->error_length, breaks);
        if (end == TB_STR_NOT_FOUND)
        {
            end = outcome->error_length;
        }
        used += tb_fmt_buffer(buffer + used, capacity - used, "%s%.*s", used > 0 ? "; " : "",
                              (int)(end - begin), outcome->error + begin);
        if (used >= capacity)
        {
            /* Cut short, and terminated, by the buffer. */
            break;
        }
        begin = end;
    }
    return buffer[0] != '\0';
}
