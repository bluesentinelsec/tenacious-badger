/* What a tool's run and a run of its tests share (badger/tool.h): its
 * project loaded and checked to run, its features granted, its directory
 * mounted, and the diagnostics of what cannot run, in decision 0010's one
 * shape. Private to src/tool. */
#ifndef TB_TOOL_INTERNAL_H
#define TB_TOOL_INTERNAL_H

#include "badger/script.h"

#include <stdbool.h>
#include <stddef.h>

struct tb_data_registry;
struct tb_data_diagnostics;
struct tb_project;
struct tb_vfs;

/* A tool's Ruby is its whole directory, mounted at the VFS's root, so that
 * a require is rooted at the project (decision 0011): "lib/cli/app" is
 * lib/cli/app.rb. Its entrypoint is main.rb at the root. */
#define TB_TOOL_ENTRY "main"
#define TB_TOOL_ENTRY_FILE "main.rb"

/* A tool project, opened: what a run holds, released by tb_tool_close(). */
typedef struct tb_tool_session
{
    const tb_script_console *console;
    struct tb_data_registry *registry;
    struct tb_data_diagnostics *diagnostics;
    struct tb_project *project;
    const char **features;
    size_t feature_count;
    char *source;
    struct tb_vfs *vfs;
} tb_tool_session;

/* Writes a line, formatted, to the console's error stream. */
void tb_tool_say(const tb_script_console *console, const char *format, ...);

/* Opens the project in `directory`: its manifest loaded to run, its type
 * checked to be a tool, its features checked, and its directory mounted.
 * false, said on the console's error stream, when it cannot run; the
 * session is closed either way with tb_tool_close(). */
bool tb_tool_open(tb_tool_session *session, const char *directory);

/* A script configuration for the session: its VFS, its one root, its
 * features and its console. */
tb_script_config tb_tool_script_config(const tb_tool_session *session);

/* Releases what a session holds; a session never opened is accepted. */
void tb_tool_close(tb_tool_session *session);

/* Writes what a script raised and did not rescue, as Ruby writes it: where,
 * the message and the class, then each frame it came through. */
void tb_tool_say_raised(const tb_script_console *console, const tb_script_error *error);

/* Writes why a file could not be required: a syntax error as a diagnostic,
 * anything else as tb_tool_say_raised() writes it. */
void tb_tool_say_not_loaded(const tb_script_console *console, const tb_script_error *error);

#endif
