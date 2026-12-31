/* How Linux builds a program (build_internal.h): GCC or Clang, as cc;
 * an ELF linked statically but for the C library, stripped in release, and
 * shipped unsigned, as Linux programs are. */
#include "build_host_unix.h"

#include <stdbool.h>

static const tb_build_host_info tb_build_linux = {"linux",
                                                  "",
                                                  "lib",
                                                  "lib",
                                                  ".so",
                                                  false,
                                                  true,
                                                  "linux-" TB_BUILD_HOST_ARCH,
                                                  TB_BUILD_DESKTOP_ENTRY};

const tb_build_host_info *tb_build_host(void)
{
    return &tb_build_linux;
}

bool tb_build_host_find_compiler(tb_build_session *session)
{
    return tb_build_unix_find_compiler(
        session, "install GCC or Clang and CMake, as on Debian and Ubuntu: sudo apt install "
                 "build-essential cmake; on Fedora: sudo dnf install gcc make cmake; on Arch: "
                 "sudo pacman -S base-devel cmake");
}

bool tb_build_host_sign(tb_build_session *session, const char *program)
{
    (void)session;
    (void)program;
    return true;
}

void tb_build_host_runner_arguments(tb_build_session *session, tb_build_strings *arguments)
{
    (void)session;
    (void)arguments;
}
