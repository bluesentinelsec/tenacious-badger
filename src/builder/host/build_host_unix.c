#define _CRT_SECURE_NO_WARNINGS /* getenv returns borrowed storage by design. */
/* What Linux and macOS share in building a program (build_host_unix.h): the
 * C compiler is $CC, or cc, as CMake finds it, with CMake's default
 * generator. */
#include "build_host_unix.h"

#include "badger/fmt.h"
#include "badger/str.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>

bool tb_build_unix_find_compiler(tb_build_session *session, const char *install)
{
    const char *compiler = getenv("CC");
    if (compiler == NULL || compiler[0] == '\0')
    {
        compiler = "cc";
    }
    static const char *const version_argument[] = {"--version"};
    char *version = tb_build_capture(compiler, version_argument, 1);
    if (version == NULL)
    {
        tb_build_error(session,
                       "badger build: error: no C compiler was found (%s): %s [toolchain]\n",
                       compiler, install);
        return false;
    }
    size_t end = tb_str_find_char(version, 0, TB_STR_END, '\n');
    char *line =
        tb_str_sub(NULL, version, 0, end == TB_STR_NOT_FOUND ? tb_str_length(version) : end);
    session->toolchain.identity = tb_fmt_string(NULL, "%s: %s", compiler, line);
    tb_str_free(NULL, line);
    tb_str_free(NULL, version);
    return true;
}
