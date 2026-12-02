/* What the Linux and macOS build hosts share. Private to src/builder. */
#ifndef TB_BUILD_HOST_UNIX_H
#define TB_BUILD_HOST_UNIX_H

#include "../build_internal.h"

#include <stdbool.h>

/* Finds $CC, or cc, into the toolchain's identity; false, said with
 * `install`, what to do to have one. */
bool tb_build_unix_find_compiler(tb_build_session *session, const char *install);

#endif
