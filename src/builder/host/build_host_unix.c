#define _CRT_SECURE_NO_WARNINGS /* getenv returns borrowed storage by design. */
/* What Linux and macOS share in building a program (build_host_unix.h): the
 * compilers are $CC and $CXX, or cc and c++, as CMake finds them, with CMake's
 * default generator. */
#include "build_host_unix.h"

#include "badger/fmt.h"
#include "badger/str.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>

/* A compiler and what it says of itself, "cc: ..."; NULL, said, when it is not there. */
static char *tb_build_unix_identify(const tb_build_session *session, const char *language,
                                    const char *variable, const char *usual, const char *install)
{
    const char *compiler = getenv(variable);
    if (compiler == NULL || compiler[0] == '\0')
    {
        compiler = usual;
    }
    static const char *const version_argument[] = {"--version"};
    char *version = tb_build_capture(compiler, version_argument, 1);
    if (version == NULL)
    {
        tb_build_error(session,
                       "badger build: error: no %s compiler was found (%s): %s [toolchain]\n",
                       language, compiler, install);
        return NULL;
    }
    size_t end = tb_str_find_char(version, 0, TB_STR_END, '\n');
    char *line =
        tb_str_sub(NULL, version, 0, end == TB_STR_NOT_FOUND ? tb_str_length(version) : end);
    char *const identity = tb_fmt_string(NULL, "%s: %s", compiler, line);
    tb_str_free(NULL, line);
    tb_str_free(NULL, version);
    return identity;
}

bool tb_build_unix_find_compiler(tb_build_session *session, const char *install)
{
    session->toolchain.identity = tb_build_unix_identify(session, "C", "CC", "cc", install);
    if (session->toolchain.identity == NULL || !session->project.cpp)
    {
        return session->toolchain.identity != NULL;
    }
    char *const cpp = tb_build_unix_identify(session, "C++", "CXX", "c++", install);
    if (cpp == NULL)
    {
        return false;
    }
    char *const both = tb_fmt_string(NULL, "%s; %s", session->toolchain.identity, cpp);
    tb_str_free(NULL, cpp);
    tb_str_free(NULL, session->toolchain.identity);
    session->toolchain.identity = both;
    return true;
}
