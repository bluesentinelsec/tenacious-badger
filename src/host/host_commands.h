/* The host's commands beyond the studio and its demos, each the front end
 * of a runtime API, registered by tb_host_main(); and tested in
 * tb_internal_tests. */
#ifndef TB_HOST_COMMANDS_H
#define TB_HOST_COMMANDS_H

#include "badger/build.h"
#include "badger/cli.h"
#include "badger/command.h"
#include "badger/host.h"

/* `NAME new` and `NAME init`: a new project (badger/project_new.h), as
 * docs/badger-new.md specifies. The call's context, when not NULL, is the
 * tb_vcs_registry to use in place of the built-in backends. */
int tb_host_command_new(const tb_command_call *call);

/* `NAME run [--args ARGUMENTS...]`: the tool project in the current
 * directory run (badger/tool.h) with its program's arguments, those after
 * `--args`; its exit code is the command's. */
int tb_host_command_run(const tb_command_call *call);

/* `NAME repl [--no-history] [--keys KEYS] [--gui]`: the Ruby REPL
 * (badger/ruby_repl.h) in the current directory, on the terminal, from a
 * pipe, or handed the keys given with no terminal; its exit code is that of
 * `exit`, or 0 once the input ends. With --gui, the plugin named `repl` in
 * the host's window, as tb_host_open_plugin() opens it. */
int tb_host_command_repl(const tb_command_call *call);

/* Open the plugin named `name` by itself, as `studio --plugin NAME` does,
 * for a command whose call's context is the host's command line (the
 * studio's commands, and repl): its exit status is the studio's. */
int tb_host_open_plugin(const tb_command_call *call, const char *name);

/* The current directory, where the project of a command is; false, said. */
bool tb_host_project_directory(const tb_command_call *call, char *directory, size_t capacity);

/* Whether the project in a directory is to be compiled, being in any language but
 * Ruby. A directory with no project that loads is not: the commands' other path
 * says what is wrong with it. */
bool tb_host_project_is_native(const char *directory);
bool tb_host_project_is_ruby(const char *directory);

/* --engine, as every command that builds a project takes it: the engine to build with
 * this time, in place of the project's own. */
tb_cli_option tb_host_engine_option(const char **engine);

/* Whether --engine may be given for a tool in Ruby, which this badger itself runs: only
 * when it was not. False, said. */
bool tb_host_check_no_engine(const tb_command_call *call, const char *engine);

/* How a command was told that a project's files ship, by the options that
 * tb_host_files_option() makes. Zero-initialize. */
typedef struct tb_host_files_given
{
    size_t data; /* Which of --data's choices, when `data_given`. */
    bool data_given;
    tb_build_files files; /* The rest, as they are given. */
} tb_host_files_given;

/* The options that fill it, each by its number: build and package take every one, and pack
 * those that give a key. */
typedef enum tb_host_files_flag
{
    TB_HOST_FILES_DATA,
    TB_HOST_FILES_OBFUSCATE,
    TB_HOST_FILES_KEY_FILE,
    TB_HOST_FILES_PASSWORD,
    TB_HOST_FILES_PASSWORD_FILE,
    TB_HOST_FILES_RANDOM_KEY
} tb_host_files_flag;
tb_cli_option tb_host_files_option(tb_host_files_given *files, tb_host_files_flag flag);

/* What they say together; and warns of a password that a shell may keep. */
tb_build_files tb_host_take_files(const tb_command_call *call, const tb_host_files_given *files);

/* Whether one build at most was asked for: false, said, for --debug and --release
 * together. */
bool tb_host_check_one_build(const tb_command_call *call, bool debug, bool release);

/* `NAME test [--run TEXT] [--json] [--debug] [--release] [--engine ENGINE]`: the tests of the
 * project in the current directory run (badger/project_build.h, badger/tool.h); 0 when every test
 * passes, and 1 otherwise. */
int tb_host_command_test(const tb_command_call *call);

/* `NAME build`, and for a tool in Ruby `NAME package` and `NAME dist`: the
 * project in the current directory built (badger/project_build.h), or shipped as
 * docs/badger-build.md specifies (badger/build.h); 0 when it was, 1 when it could not be,
 * and 2 for options that contradict. */
int tb_host_command_build(const tb_command_call *call);

/* `NAME release [--dry-run] [--check TAG] [--publish TAG [--notes FILE]]`: the version of the
 * project in the current directory tagged, or its packages published
 * (badger/project_release.h); 0 when it was, 1 when it could not be, and 2 for a usage
 * error. */
int tb_host_command_release(const tb_command_call *call);

/* `NAME upgrade [--engine ENGINE]`: the project in the current directory moved to a newer
 * engine, or the one named (badger/project_build.h); 0 when it is built with it from now
 * on, 1 when it could not be moved, and 2 for a usage error. */
int tb_host_command_upgrade(const tb_command_call *call);

/* `NAME package [--no-check] [--engine ENGINE]`: the project in the current directory made into
 * what people download (badger/project_build.h), or, of a tool in Ruby, what
 * tb_host_command_build() does; 0 when it was, 1 when it could not be, and 2 for a
 * usage error. */
int tb_host_command_package(const tb_command_call *call);

/* `NAME pack --output FILE --directory DIR...`: directories in one package, obfuscated
 * where that or a key is asked for (badger/pack.h); 0 when it was made, 1 when it could not
 * be, and 2 for a usage error. */
int tb_host_command_pack(const tb_command_call *call);

/* `NAME doc [--symbol SYMBOL] [--unexported] [--all] [--src] [--json]`: the documentation of
 * the project in the current directory (badger/doc.h), as go doc shows Go's;
 * docs/badger-doc.md specifies it. */
int tb_host_command_doc(const tb_command_call *call);

/* `NAME format [--check] [--diff]` and `NAME fmt`: the Ruby of the project
 * in the current directory formatted (badger/ruby_format.h), as
 * docs/badger-format.md specifies; 0 when every file is formatted, or was,
 * with nothing reported, and 1 otherwise. */
int tb_host_command_format(const tb_command_call *call);

/* Build the host's screens from its content, without a window, as
 * `NAME selftest` does: its content directory found beside the executable or
 * in a macOS bundle's Resources, and in a developer build the source
 * content over it. Says so on standard output; returns EXIT_SUCCESS, or
 * EXIT_FAILURE with why on standard error. Only `options`'s name, settings,
 * engine, entries, categories and content are read. */
int tb_host_check_content(const tb_host_options *options);

/* A game's command line, read and run: what tb_host_play() does once it has
 * the process's arguments, the program's name first. Returns the status the
 * process exits with. */
int tb_host_play_command(const tb_host_game *game, size_t count, const char *const *arguments);

#endif
