/* The build host of a system badger does not support (build_internal.h):
 * each function reports "not implemented" and ends the process, as the
 * default platform adapter's do. A port adds build_host_<system>.c. */
#include "../build_internal.h"

#include "badger/platform.h"
#include "badger/str.h"

#include <stdbool.h>
#include <stddef.h>

static TB_NORETURN void tb_build_host_not_implemented(const char *function)
{
    static const char before[] = "badger: build host: ";
    static const char after[] = ": not implemented on this platform; add "
                                "src/builder/host/build_host_<system>.c\n";
    tb_platform_write_error(before, sizeof(before) - 1);
    tb_platform_write_error(function, tb_str_length(function));
    tb_platform_write_error(after, sizeof(after) - 1);
    tb_platform_abort();
}

const tb_build_host_info *tb_build_host(void)
{
    tb_build_host_not_implemented("tb_build_host");
}

bool tb_build_host_find_compiler(tb_build_session *session)
{
    (void)session;
    tb_build_host_not_implemented("tb_build_host_find_compiler");
}

bool tb_build_host_sign(tb_build_session *session, const char *program)
{
    (void)session;
    (void)program;
    tb_build_host_not_implemented("tb_build_host_sign");
}

void tb_build_host_runner_arguments(tb_build_session *session, tb_build_strings *arguments)
{
    (void)session;
    (void)arguments;
    tb_build_host_not_implemented("tb_build_host_runner_arguments");
}
