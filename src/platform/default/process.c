#include "badger/process.h"

#include "not_implemented.h"

/* Standard C gives main its arguments, but says nothing of their encoding,
 * which is each system's own. */

bool tb_process_get_arguments(int count, char **values, tb_arguments *arguments)
{
    (void)count;
    (void)values;
    (void)arguments;
    tb_default_not_implemented("platform.process", "tb_process_get_arguments");
}

void tb_process_release_arguments(tb_arguments *arguments)
{
    (void)arguments;
    tb_default_not_implemented("platform.process", "tb_process_release_arguments");
}

bool tb_process_write_output_to(const char *path)
{
    (void)path;
    tb_default_not_implemented("platform.process", "tb_process_write_output_to");
}

bool tb_process_write(tb_process_stream stream, const void *bytes, size_t length)
{
    (void)stream;
    (void)bytes;
    (void)length;
    tb_default_not_implemented("platform.process", "tb_process_write");
}

bool tb_process_read_input(void *bytes, size_t capacity, size_t *length)
{
    (void)bytes;
    (void)capacity;
    (void)length;
    tb_default_not_implemented("platform.process", "tb_process_read_input");
}

size_t tb_process_current_directory(char *buffer, size_t capacity)
{
    (void)buffer;
    (void)capacity;
    tb_default_not_implemented("platform.process", "tb_process_current_directory");
}

bool tb_process_set_current_directory(const char *path)
{
    (void)path;
    tb_default_not_implemented("platform.process", "tb_process_set_current_directory");
}

bool tb_process_input_is_terminal(void)
{
    tb_default_not_implemented("platform.process", "tb_process_input_is_terminal");
}

bool tb_process_output_is_terminal(void)
{
    tb_default_not_implemented("platform.process", "tb_process_output_is_terminal");
}

bool tb_process_error_is_terminal(void)
{
    tb_default_not_implemented("platform.process", "tb_process_error_is_terminal");
}

bool tb_process_is_discarded(tb_process_stream stream)
{
    (void)stream;
    tb_default_not_implemented("platform.process", "tb_process_is_discarded");
}

bool tb_process_enable_escapes(tb_process_stream stream)
{
    (void)stream;
    tb_default_not_implemented("platform.process", "tb_process_enable_escapes");
}

tb_process_status tb_process_run(const tb_process_command *command, tb_process_outcome *outcome)
{
    (void)command;
    (void)outcome;
    tb_default_not_implemented("platform.process", "tb_process_run");
}
