/* What the parts of a script state share: the state itself, and how they
 * record errors and run source. Private to src/script. */
#ifndef TB_SCRIPT_INTERNAL_H
#define TB_SCRIPT_INTERNAL_H

#include "badger/allocator.h"
#include "badger/script.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct mrb_state;
struct RData;
struct tb_vfs;
struct tb_log;
struct tb_data_registry;
struct tb_script_native_class;

/* Features the engine knows, at most: a state keeps which it is granted. */
#define TB_SCRIPT_FEATURE_SLOTS 32

/* A list of owned names: the files required, and the files being required. */
typedef struct tb_script_names
{
    char **names;
    size_t count;
    size_t capacity;
} tb_script_names;

struct tb_script
{
    struct mrb_state *mrb;
    tb_allocator allocator;
    bool custom_allocator;
    struct tb_vfs *vfs;
    /* The project's script roots, owned; "" is the whole VFS. */
    char **roots;
    size_t root_count;
    struct tb_log *log;
    /* Where script classes register their types; NULL for nowhere. */
    struct tb_data_registry *registry;
    /* Whether a script's bytecode is read where its source is not. */
    bool bytecode;
    /* The instances not yet destroyed, newest first. */
    tb_script_instance *instances;
    /* The Badger::InputEvent every on_input is given, kept from the collector. */
    struct RData *input_event;
    tb_script_names required;
    tb_script_names requiring;
    tb_script_error error;
    char *error_class;
    char *error_message;
    char *error_file;
    char *error_backtrace;
    /* The debugger attached, or NULL; released with the state. */
    tb_script_debugger *debugger;
    /* Which features it is granted, by their index in the catalog. */
    bool granted[TB_SCRIPT_FEATURE_SLOTS];
    /* The console feature's: where it reads and writes; ARGV, owned; and
     * the input read and not yet given, owned, and whether it has ended. */
    const tb_script_console *console;
    char **arguments;
    size_t argument_count;
    char *input;
    size_t input_length;
    size_t input_capacity;
    bool input_ended;
    /* Badger::Test's (script_test.c): whether the state defines it, and the
     * names of the tests the last count collected, owned. */
    bool test_defined;
    char **test_names;
    size_t test_count;
    /* Native libraries (script_native.c): the registry `require` finds them
     * in, borrowed; the names of those this state required, owned, each one
     * use of its entry until the state is destroyed; of those whose
     * definitions ran; and the classes it defined in C, released after the
     * VM, whose objects they release. */
    struct tb_script_libraries *libraries;
    tb_script_names native_held;
    tb_script_names native_required;
    struct tb_script_native_class *native_classes;
    /* The session open on the state (script_session.c), borrowed: its
     * owner destroys it before the state. NULL for none. */
    tb_script_session *session;
};

/* Appends an owned name to a list, which takes it. */
void tb_script_names_push(tb_script_names *names, char *name);

/* The index of a name in a list; SIZE_MAX for none. */
size_t tb_script_names_find(const tb_script_names *names, const char *name);

/* Releases a list and its names. */
void tb_script_names_release(tb_script_names *names);

/* Why a script may not require a name, or NULL when it may. */
const char *tb_script_name_fault(const char *name);

/* Requires a native library of the state's registry by its name, once:
 * false when the registry holds none of the name, which is then a file's.
 * On true, `*ran` says whether its definitions ran now, and `*outcome` is
 * OK, or RAISED with a LoadError recorded that says why they failed. */
bool tb_script_native_require(tb_script *script, const char *name, bool *ran,
                              tb_script_result *outcome);

/* Releases what the state's native libraries and classes hold: called once
 * its VM is closed, which released every object they wrapped. */
void tb_script_native_release(tb_script *script);

/* A copy of `length` bytes of text, terminated, on the engine's heap. */
char *tb_script_copy(const char *text, size_t length);

/* Releases a copy, and sets the pointer to NULL. */
void tb_script_release_text(char **text);

/* Forgets the last error. */
void tb_script_clear_error(tb_script *script);

/* Records an error, and returns its result. */
tb_script_result tb_script_fail(tb_script *script, tb_script_result result, const char *class_name,
                                const char *message, const char *file, int32_t line,
                                const char *backtrace);

/* Records the exception in mrb->exc, which a script raised and did not
 * rescue, and clears it. Returns RAISED, or NO_MEMORY for NoMemoryError. */
tb_script_result tb_script_fail_raised(tb_script *script);

/* Compiles and runs source named `name`, as tb_script_eval() does. */
tb_script_result tb_script_run(tb_script *script, const char *name, const char *source,
                               size_t length, bool from_ruby);

/* Loads and runs the bytecode of the file named `name`, as tb_script_run()
 * runs its source; tb_script_compile() made it. */
tb_script_result tb_script_run_bytecode(tb_script *script, const char *name, const uint8_t *bytes,
                                        size_t size, bool from_ruby);

/* Defines Badger::Actor in a new state. OK, or why not, recorded. */
tb_script_result tb_script_actor_define(tb_script *script);

/* Defines Badger::Log, the engine's loggers (script_log.c). OK, or why not,
 * recorded. */
tb_script_result tb_script_log_define(tb_script *script);

/* Defines Badger::Data, the project's data files (script_data.c). OK, or why
 * not, recorded. */
tb_script_result tb_script_data_define(tb_script *script);

/* Defines Badger::Cli, a program's command line (script_cli.c). OK, or why
 * not, recorded. */
tb_script_result tb_script_cli_define(tb_script *script);

/* Defines Badger::Math, the engine's vectors and matrices (script_math.c).
 * OK, or why not, recorded. */
tb_script_result tb_script_math_define(tb_script *script);

/* Defines what the granted features define, and the hooks that make the
 * rest raise Badger::FeatureMissing (script_feature.c). OK, or why not,
 * recorded. */
tb_script_result tb_script_features_define(tb_script *script);

/* The debugger's are in script_debug.c: tb_script_debugger_detach() is
 * called as a state is destroyed, while its VM is open. */

/* Defines Badger::Test, for a state of tests (script_test.c). OK, or why
 * not, recorded. */
tb_script_result tb_script_test_define(tb_script *script);

/* Releases the names of the tests a state collected. */
void tb_script_test_release(tb_script *script);

/* Releases every instance a state has left, before the state closes. */
void tb_script_actor_release(tb_script *script);

#endif
