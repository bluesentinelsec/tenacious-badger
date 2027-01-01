/* What a native program is linked to: the shared libraries the system finds before the
 * program starts, and whether it has symbols, read from its file. The three formats are
 * read on every system. Private to the builder. */
#ifndef TB_BUILD_LINKS_H
#define TB_BUILD_LINKS_H

#include "build_internal.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Adds the names of the libraries that a 64-bit Windows, Linux or macOS program is
 * linked to, in the file's order. False for bytes that are not such a program, or
 * a damaged one, with what was read so far added. */
bool tb_build_read_links(const uint8_t *bytes, size_t size, tb_build_strings *links);

/* Whether a 64-bit Windows, Linux or macOS program was linked for a debugger: on
 * Windows one that names a file of symbols, on Linux one with its symbol table, and on
 * macOS one that says where its symbols are. False, with `symbols` false, for bytes that
 * are not such a program, or a damaged one. */
bool tb_build_read_symbols(const uint8_t *bytes, size_t size, bool *symbols);

/* The newest version of glibc that a 64-bit Linux program takes a function of: 34 in
 * `minor` for glibc 2.34, and 0 for a program that takes none, or is not of Linux. It starts
 * where glibc is that new. False, with 0, for a damaged program. */
bool tb_build_read_glibc(const uint8_t *bytes, size_t size, uint32_t *minor);

/* Whether every machine with the program's system has a library: a system's own
 * libraries, and not those of a compiler or a package manager. */
bool tb_build_link_is_system(const char *name);

#endif
