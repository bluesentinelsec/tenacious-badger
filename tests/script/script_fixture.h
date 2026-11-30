/* The files of the tests of badger/script.h: tests/data/script, embedded by
 * the build, and served by a VFS of the test's own, as a game's files are. */
#ifndef SCRIPT_FIXTURE_H
#define SCRIPT_FIXTURE_H

#include "badger/vfs.h"

/**
 * Mounts one directory of tests/data/script at the root of a VFS, under a
 * prefix: with directory "game" and prefix "Game/scripts", the VFS name
 * "Game/scripts/lib/ship.rb" reads tests/data/script/game/lib/ship.rb.
 * Each string is borrowed and must outlive the VFS. Ends the case when the
 * mount fails.
 */
void script_fixture_mount(tb_vfs *vfs, const char *directory, const char *prefix);

/**
 * The text of one embedded file, "game/main.rb", with its length; NULL when
 * there is none. It lives as long as the program.
 */
const char *script_fixture_text(const char *name, size_t *length);

#endif
