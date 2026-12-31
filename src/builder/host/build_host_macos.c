/* How macOS builds a program (build_internal.h): Apple's Clang, from the
 * Command Line Tools; a plain Mach-O, not an app bundle, stripped in
 * release and signed ad hoc, which Apple silicon requires of every program
 * it runs. */
#include "build_host_unix.h"

#include <stdbool.h>
#include <stddef.h>

static const tb_build_host_info tb_build_macos = {"macos",
                                                  "",
                                                  "lib",
                                                  "lib",
                                                  ".dylib",
                                                  false,
                                                  true,
                                                  "macos-" TB_BUILD_HOST_ARCH,
                                                  TB_BUILD_DESKTOP_BUNDLE};

const tb_build_host_info *tb_build_host(void)
{
    return &tb_build_macos;
}

bool tb_build_host_find_compiler(tb_build_session *session)
{
    return tb_build_unix_find_compiler(
        session, "install Apple's Command Line Tools with xcode-select --install, and CMake from "
                 "https://cmake.org/download or with brew install cmake");
}

bool tb_build_host_sign(tb_build_session *session, const char *program)
{
    const char *const arguments[] = {"--force", "--sign", "-", program};
    return tb_build_run_program(session, "signing the program ad hoc", "codesign", arguments,
                                sizeof(arguments) / sizeof(arguments[0]), NULL);
}

void tb_build_host_runner_arguments(tb_build_session *session, tb_build_strings *arguments)
{
    (void)session;
    (void)arguments;
}
