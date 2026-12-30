/* badger/script.h, sessions: entries evaluated one after another at the top
 * level of a state with their local variables kept, as a REPL needs; their
 * values given back as inspect writes them; errors that name the session and
 * count its lines on; and what a REPL's editor asks without running
 * anything: whether an entry is whole, its tokens, and the names in reach. */
#include "badger/test.h"

#include "script_fixture.h"

#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/script.h"
#include "badger/str.h"
#include "badger/vfs.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

/* A state over an empty VFS, granted the console, and a session on it. */
typedef struct session_fixture
{
    tb_vfs *vfs;
    tb_script *script;
    tb_script_session *session;
} session_fixture;

static bool session_discard(void *context, tb_script_stream stream, const char *bytes,
                            size_t length)
{
    (void)context;
    (void)stream;
    (void)bytes;
    (void)length;
    return true;
}

static bool session_no_input(void *context, char *bytes, size_t capacity, size_t *length)
{
    (void)context;
    (void)bytes;
    (void)capacity;
    *length = 0;
    return true;
}

static bool session_flush(void *context)
{
    (void)context;
    return true;
}

static const tb_script_console session_console = {session_discard, session_no_input, session_flush,
                                                  NULL};

static session_fixture session_open(void)
{
    session_fixture fixture = {tb_vfs_create(NULL), NULL, NULL};
    script_fixture_mount(fixture.vfs, "game", "Game/scripts");
    static const char *const features[] = {"console"};
    static const char *const roots[] = {"Game/scripts"};
    tb_script_config config = TB_SCRIPT_CONFIG_INIT;
    config.vfs = fixture.vfs;
    config.roots = roots;
    config.root_count = 1;
    config.features = features;
    config.feature_count = 1;
    config.console = &session_console;
    TB_TEST_REQUIRE_UINT(tb_script_create(&config, &fixture.script), ==, TB_SCRIPT_OK);
    TB_TEST_REQUIRE_UINT(tb_script_session_create(fixture.script, NULL, &fixture.session), ==,
                         TB_SCRIPT_OK);
    return fixture;
}

static void session_close(session_fixture *fixture)
{
    tb_script_session_destroy(fixture->session);
    tb_script_destroy(fixture->script);
    tb_vfs_destroy(fixture->vfs);
}

/* Evaluates an entry that must succeed, and checks what inspect wrote. */
static void session_expect(tb_script_session *session, const char *entry, const char *inspect)
{
    tb_script_value value = {0};
    const tb_script_result result =
        tb_script_session_eval(session, entry, tb_str_length(entry), &value);
    if (result != TB_SCRIPT_OK)
    {
        TB_TEST_CONTEXT("%s: %s", entry,
                        tb_script_last_error(tb_script_session_script(session))->message);
    }
    TB_TEST_REQUIRE_UINT(result, ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_STRING(value.inspect, ==, inspect);
    TB_TEST_EXPECT_UINT(value.length, ==, tb_str_length(inspect));
}

static tb_script_result session_eval(tb_script_session *session, const char *entry)
{
    return tb_script_session_eval(session, entry, tb_str_length(entry), NULL);
}

static tb_script_entry_status session_check(tb_script_session *session, const char *entry)
{
    return tb_script_session_check(session, entry, tb_str_length(entry));
}

/* ---------------------------------------------------------------------------
 * Evaluating.
 * ------------------------------------------------------------------------- */

/* What one entry assigns, the next reads, as at irb's prompt; and each
 * value comes back as inspect writes it, with its class. */
TB_TEST(script_session, locals_are_kept_from_one_entry_to_the_next)
{
    session_fixture fixture = session_open();
    session_expect(fixture.session, "x = 6 * 7", "42");
    session_expect(fixture.session, "y = x + 1", "43");
    session_expect(fixture.session, "[x, y, \"z\", :w, nil]", "[42, 43, \"z\", :w, nil]");
    tb_script_value value = {0};
    TB_TEST_REQUIRE_UINT(tb_script_session_eval(fixture.session, "1.5", 3, &value), ==,
                         TB_SCRIPT_OK);
    TB_TEST_EXPECT_STRING(value.class_name, ==, "Float");
    TB_TEST_EXPECT(!value.inspect_failed);
    session_close(&fixture);
}

/* A local an entry adds begins as nil, whatever an earlier entry left in
 * the frame, and a block keeps the locals it closed over as they change. */
TB_TEST(script_session, new_locals_begin_as_nil_and_blocks_keep_theirs)
{
    session_fixture fixture = session_open();
    session_expect(fixture.session, "[1, 2, 3].map do |v| v * 100 end.sum", "600");
    session_expect(fixture.session, "if false then fresh = 1 end; fresh", "nil");
    session_expect(fixture.session, "a = 1; read = -> { a }; read.call", "1");
    session_expect(fixture.session, "b = 2; a = 10; read.call + b", "12");
    session_close(&fixture);
}

/* `_` is the value of the last entry that ran. */
TB_TEST(script_session, the_last_value_is_underscore)
{
    session_fixture fixture = session_open();
    session_expect(fixture.session, "_", "nil");
    session_expect(fixture.session, "20 + 1", "21");
    session_expect(fixture.session, "_ * 2", "42");
    TB_TEST_EXPECT_UINT(session_eval(fixture.session, "raise \"no value\""), ==, TB_SCRIPT_RAISED);
    session_expect(fixture.session, "_", "42");
    session_close(&fixture);
}

/* An error names the session and the line, counted on from the entries
 * before it, and its backtrace goes through the methods entries defined. */
TB_TEST(script_session, errors_name_the_session_and_count_its_lines_on)
{
    session_fixture fixture = session_open();
    const tb_script_error *error = tb_script_last_error(fixture.script);
    session_expect(fixture.session, "def fail_here\n  raise ArgumentError, \"bad\"\nend",
                   ":fail_here");
    TB_TEST_EXPECT_UINT(session_eval(fixture.session, "fail_here"), ==, TB_SCRIPT_RAISED);
    TB_TEST_EXPECT_STRING(error->class_name, ==, "ArgumentError");
    TB_TEST_EXPECT_STRING(error->message, ==, "bad");
    TB_TEST_EXPECT_STRING(error->file, ==, "(repl)");
    TB_TEST_EXPECT_INT(error->line, ==, 2);
    TB_TEST_EXPECT(tb_str_find(error->backtrace, 0, TB_STR_END, "(repl):2:in fail_here") !=
                   TB_STR_NOT_FOUND);
    TB_TEST_EXPECT(tb_str_find(error->backtrace, 0, TB_STR_END, "(repl):4") != TB_STR_NOT_FOUND);

    TB_TEST_EXPECT_UINT(session_eval(fixture.session, "1 + )"), ==, TB_SCRIPT_SYNTAX_ERROR);
    TB_TEST_EXPECT_STRING(error->class_name, ==, "SyntaxError");
    TB_TEST_EXPECT_INT(error->line, ==, 5);
    session_close(&fixture);
}

/* A syntax error runs nothing and adds no local; a raise keeps every local
 * assigned before it. */
TB_TEST(script_session, a_failed_entry_keeps_the_locals_before_it)
{
    session_fixture fixture = session_open();
    session_expect(fixture.session, "kept = 1", "1");
    TB_TEST_EXPECT_UINT(session_eval(fixture.session, "kept = 2; lost = 3; 1 + )"), ==,
                        TB_SCRIPT_SYNTAX_ERROR);
    session_expect(fixture.session, "kept", "1");
    TB_TEST_EXPECT_UINT(session_eval(fixture.session, "lost"), ==, TB_SCRIPT_RAISED);
    TB_TEST_EXPECT_UINT(session_eval(fixture.session, "kept = 5; raise \"after\""), ==,
                        TB_SCRIPT_RAISED);
    session_expect(fixture.session, "kept", "5");
    session_close(&fixture);
}

/* `exit` is a SystemExit with its status, for the REPL to end on. */
TB_TEST(script_session, an_exit_raises_with_its_status)
{
    session_fixture fixture = session_open();
    TB_TEST_EXPECT_UINT(session_eval(fixture.session, "exit(3)"), ==, TB_SCRIPT_RAISED);
    const tb_script_error *error = tb_script_last_error(fixture.script);
    TB_TEST_EXPECT_STRING(error->class_name, ==, "SystemExit");
    TB_TEST_EXPECT_INT(error->exit_status, ==, 3);
    session_close(&fixture);
}

/* A value whose inspect raises is still given, as Ruby's default to_s. */
TB_TEST(script_session, a_value_whose_inspect_raises_is_still_shown)
{
    session_fixture fixture = session_open();
    TB_TEST_REQUIRE_UINT(
        session_eval(fixture.session, "class Odd\n  def inspect\n    raise \"no\"\n  end\nend"), ==,
        TB_SCRIPT_OK);
    tb_script_value value = {0};
    TB_TEST_REQUIRE_UINT(tb_script_session_eval(fixture.session, "Odd.new", 7, &value), ==,
                         TB_SCRIPT_OK);
    TB_TEST_EXPECT(value.inspect_failed);
    TB_TEST_EXPECT(tb_str_starts_with(value.inspect, "#<Odd:"));
    TB_TEST_EXPECT_STRING(value.class_name, ==, "Odd");
    session_close(&fixture);
}

/* A state has one session at a time, and a new one forgets the locals of
 * the last, but not what it defined. */
TB_TEST(script_session, a_state_has_one_session_at_a_time)
{
    session_fixture fixture = session_open();
    tb_script_session *second = NULL;
    TB_TEST_EXPECT_UINT(tb_script_session_create(fixture.script, "(other)", &second), ==,
                        TB_SCRIPT_IN_USE);
    TB_TEST_EXPECT(second == NULL);
    session_expect(fixture.session, "local = 1; def defined_here = 7", ":defined_here");
    tb_script_session_destroy(fixture.session);
    TB_TEST_REQUIRE_UINT(tb_script_session_create(fixture.script, "(other)", &fixture.session), ==,
                         TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(session_eval(fixture.session, "local"), ==, TB_SCRIPT_RAISED);
    TB_TEST_EXPECT_STRING(tb_script_last_error(fixture.script)->file, ==, "(other)");
    session_expect(fixture.session, "defined_here", "7");
    session_close(&fixture);
}

/* An entry requires the scripts of the state's roots, as a program does. */
TB_TEST(script_session, entries_require_the_states_scripts)
{
    session_fixture fixture = session_open();
    session_expect(fixture.session, "$order = []", "[]");
    session_expect(fixture.session, "require(\"lib/ship\")", "true");
    session_expect(fixture.session, "ship = Ship.new; ship.class", "Ship");
    session_close(&fixture);
}

/* ---------------------------------------------------------------------------
 * Reading without running.
 * ------------------------------------------------------------------------- */

/* Enter takes an entry once Ruby says it is whole: an open definition,
 * block, bracket, string, here document or trailing operator wants more,
 * and an error that no more text mends is whole, so that it is reported. */
TB_TEST(script_session, whether_an_entry_is_whole)
{
    session_fixture fixture = session_open();
    tb_script_session *session = fixture.session;
    static const char *const incomplete[] = {
        "def area(w, h)",       "class Ship", "[1, 2,",        "{a: 1,",
        "\"open string",        "1 +",        "x = 1 \\",      "if ready",
        "items.each do |item|", "foo.",       "<<~TEXT\nline", "begin",
        "case x\nwhen 1"};
    for (size_t index = 0; index < sizeof(incomplete) / sizeof(incomplete[0]); index++)
    {
        TB_TEST_CONTEXT("%s", incomplete[index]);
        TB_TEST_EXPECT_UINT(session_check(session, incomplete[index]), ==,
                            TB_SCRIPT_ENTRY_INCOMPLETE);
    }
    static const char *const complete[] = {"", "1 + 2", "def area(w, h)\n  w * h\nend", "[1,\n 2]",
                                           "puts(\"done\") # a comment"};
    for (size_t index = 0; index < sizeof(complete) / sizeof(complete[0]); index++)
    {
        TB_TEST_CONTEXT("%s", complete[index]);
        TB_TEST_EXPECT_UINT(session_check(session, complete[index]), ==, TB_SCRIPT_ENTRY_COMPLETE);
    }
    TB_TEST_EXPECT_UINT(session_check(session, "end"), ==, TB_SCRIPT_ENTRY_INVALID);
    TB_TEST_EXPECT_UINT(session_check(session, "1 + )"), ==, TB_SCRIPT_ENTRY_INVALID);
    /* Checking runs nothing and keeps nothing. */
    TB_TEST_EXPECT_UINT(session_check(session, "never = 1"), ==, TB_SCRIPT_ENTRY_COMPLETE);
    TB_TEST_EXPECT_UINT(session_eval(session, "never"), ==, TB_SCRIPT_RAISED);
    session_close(&fixture);
}

/* Each token says what it is, for colors: a keyword, a constant, a number,
 * a string with what it interpolates, a symbol and a label, a regular
 * expression, variables and a comment. */
TB_TEST(script_session, tokens_say_what_each_part_is)
{
    session_fixture fixture = session_open();
    const char source[] = "def go(n) = Math::PI * -2 + n # turn\n"
                          "x = \"a#{n}b\"; y = {key: :value}; @at = $g =~ /re/i";
    typedef struct expected
    {
        const char *text;
        tb_script_token_kind kind;
    } expected;
    static const expected wanted[] = {
        {"def", TB_SCRIPT_TOKEN_KEYWORD},    {"go", TB_SCRIPT_TOKEN_OTHER},
        {"Math", TB_SCRIPT_TOKEN_CONSTANT},  {"PI", TB_SCRIPT_TOKEN_CONSTANT},
        {"-", TB_SCRIPT_TOKEN_NUMBER},       {"2", TB_SCRIPT_TOKEN_NUMBER},
        {"# turn", TB_SCRIPT_TOKEN_COMMENT}, {"\"", TB_SCRIPT_TOKEN_STRING},
        {"a#{", TB_SCRIPT_TOKEN_STRING},     {"b\"", TB_SCRIPT_TOKEN_STRING},
        {"key", TB_SCRIPT_TOKEN_SYMBOL},     {"value", TB_SCRIPT_TOKEN_SYMBOL},
        {"@at", TB_SCRIPT_TOKEN_VARIABLE},   {"$g", TB_SCRIPT_TOKEN_VARIABLE},
        {"/", TB_SCRIPT_TOKEN_REGEXP},       {"re/i", TB_SCRIPT_TOKEN_REGEXP},
    };
    tb_script_token tokens[64] = TB_ZERO;
    const size_t count =
        tb_script_session_tokens(fixture.session, source, sizeof(source) - 1, tokens, 64);
    TB_TEST_REQUIRE_UINT(count, <=, 64u);
    size_t found = 0;
    for (size_t index = 0; index < count; index++)
    {
        TB_TEST_EXPECT_UINT(tokens[index].begin, <, tokens[index].end);
        TB_TEST_EXPECT(index == 0 || tokens[index - 1].end <= tokens[index].begin);
        const size_t length = tokens[index].end - tokens[index].begin;
        for (size_t want = 0; want < sizeof(wanted) / sizeof(wanted[0]); want++)
        {
            if (tb_str_length(wanted[want].text) == length &&
                memcmp(source + tokens[index].begin, wanted[want].text, length) == 0)
            {
                TB_TEST_CONTEXT("%s", wanted[want].text);
                TB_TEST_EXPECT_UINT(tokens[index].kind, ==, wanted[want].kind);
                found++;
            }
        }
    }
    TB_TEST_EXPECT_UINT(found, >=, sizeof(wanted) / sizeof(wanted[0]));
    /* With too little room, the count still says how many there are. */
    TB_TEST_EXPECT_UINT(
        tb_script_session_tokens(fixture.session, source, sizeof(source) - 1, tokens, 2), ==,
        count);
    /* An entry not yet whole has the tokens read so far. */
    TB_TEST_EXPECT_UINT(tb_script_session_tokens(fixture.session, "def f", 5, tokens, 64), ==, 2u);
    TB_TEST_EXPECT_UINT(tokens[0].kind, ==, TB_SCRIPT_TOKEN_KEYWORD);
    session_close(&fixture);
}

/* Names, as a list collects them. */
typedef struct session_names
{
    char text[8192];
    size_t length;
} session_names;

static void session_collect(void *context, tb_script_name_kind kind, const char *name,
                            size_t length)
{
    session_names *names = (session_names *)context;
    static const char *const kinds[] = {"local", "method",  "constant", "global",
                                        "ivar",  "keyword", "file",     "directory"};
    const size_t room = sizeof(names->text) - names->length;
    const size_t written = tb_fmt_buffer(names->text + names->length, room, "%s:%.*s ", kinds[kind],
                                         (int)length, name);
    if (written < room)
    {
        names->length += written;
    }
}

static bool session_has(const session_names *names, const char *entry)
{
    char wanted[256] = {0};
    (void)tb_fmt_buffer(wanted, sizeof(wanted), "%s ", entry);
    return tb_str_find(names->text, 0, TB_STR_END, wanted) != TB_STR_NOT_FOUND;
}

/* At the top level: the session's locals, the top level's instance
 * variables, globals, constants, methods an entry defined and Kernel's,
 * and keywords; but not a hook no one calls. */
TB_TEST(script_session, names_in_reach_at_the_top_level)
{
    session_fixture fixture = session_open();
    TB_TEST_REQUIRE_UINT(session_eval(fixture.session, "speed = 3; @hull = 9; $score = 0; "
                                                       "def launch = 1; LIMIT = 5"),
                         ==, TB_SCRIPT_OK);
    session_names names = TB_ZERO;
    tb_script_session_names(fixture.session, session_collect, &names);
    TB_TEST_CONTEXT("%s", names.text);
    TB_TEST_EXPECT(session_has(&names, "local:speed"));
    TB_TEST_EXPECT(session_has(&names, "ivar:@hull"));
    TB_TEST_EXPECT(session_has(&names, "global:$score"));
    TB_TEST_EXPECT(session_has(&names, "method:launch"));
    TB_TEST_EXPECT(session_has(&names, "method:puts"));
    TB_TEST_EXPECT(session_has(&names, "constant:LIMIT"));
    TB_TEST_EXPECT(session_has(&names, "constant:String"));
    TB_TEST_EXPECT(session_has(&names, "keyword:while"));
    TB_TEST_EXPECT(!session_has(&names, "method:initialize"));
    TB_TEST_EXPECT(!session_has(&names, "method:method_missing"));
    session_close(&fixture);
}

/* After a receiver: a local's public methods, a literal's by its class, a
 * constant path's, and after `::` a module's constants. */
TB_TEST(script_session, members_of_a_receiver_found_without_running_code)
{
    session_fixture fixture = session_open();
    TB_TEST_REQUIRE_UINT(
        session_eval(fixture.session,
                     "text = \"abc\"\nmodule Fleet\n  class Ship; end\n  SIZE = 3\n"
                     "  def self.launch = 1\nend"),
        ==, TB_SCRIPT_OK);
    session_names names = TB_ZERO;
    TB_TEST_EXPECT_UINT(tb_script_session_members(fixture.session, "text", 4,
                                                  TB_SCRIPT_MEMBER_METHODS, session_collect,
                                                  &names),
                        ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT(session_has(&names, "method:upcase"));
    TB_TEST_EXPECT(!session_has(&names, "method:puts"));

    names = TB_LITERAL(session_names) TB_ZERO;
    TB_TEST_EXPECT_UINT(tb_script_session_members(fixture.session, " [1, 2] ", 8,
                                                  TB_SCRIPT_MEMBER_METHODS, session_collect,
                                                  &names),
                        ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT(session_has(&names, "method:each"));
    names = TB_LITERAL(session_names) TB_ZERO;
    TB_TEST_EXPECT_UINT(tb_script_session_members(fixture.session, "2.5", 3,
                                                  TB_SCRIPT_MEMBER_METHODS, session_collect,
                                                  &names),
                        ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT(session_has(&names, "method:floor"));

    names = TB_LITERAL(session_names) TB_ZERO;
    TB_TEST_EXPECT_UINT(tb_script_session_members(fixture.session, "Fleet", 5,
                                                  TB_SCRIPT_MEMBER_CONSTANTS, session_collect,
                                                  &names),
                        ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT(session_has(&names, "constant:Ship"));
    TB_TEST_EXPECT(session_has(&names, "constant:SIZE"));
    TB_TEST_EXPECT(session_has(&names, "method:launch"));
    names = TB_LITERAL(session_names) TB_ZERO;
    TB_TEST_EXPECT_UINT(tb_script_session_members(fixture.session, "::Fleet::Ship", 13,
                                                  TB_SCRIPT_MEMBER_METHODS, session_collect,
                                                  &names),
                        ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT(session_has(&names, "method:new"));
    session_close(&fixture);
}

/* What would have to run to be found is not found, and is not run. */
TB_TEST(script_session, a_receiver_that_would_run_is_not_found)
{
    session_fixture fixture = session_open();
    TB_TEST_REQUIRE_UINT(session_eval(fixture.session, "$ran = false\ndef make\n  $ran = true\n"
                                                       "  \"made\"\nend"),
                         ==, TB_SCRIPT_OK);
    session_names names = TB_ZERO;
    static const char *const unfound[] = {"make", "make()",        "Nothing", "Fleet::Nope",
                                          "x.y",  "unknown_local", "@missing"};
    for (size_t index = 0; index < sizeof(unfound) / sizeof(unfound[0]); index++)
    {
        TB_TEST_CONTEXT("%s", unfound[index]);
        TB_TEST_EXPECT_UINT(tb_script_session_members(
                                fixture.session, unfound[index], tb_str_length(unfound[index]),
                                TB_SCRIPT_MEMBER_METHODS, session_collect, &names),
                            ==, TB_SCRIPT_NOT_FOUND);
    }
    TB_TEST_EXPECT_UINT(names.length, ==, 0u);
    session_expect(fixture.session, "$ran", "false");
    session_close(&fixture);
}

/* Writes a file under a directory, its own directory made. */
static void session_write(const char *root, const char *name, const char *text)
{
    char path[1024] = {0};
    (void)tb_fmt_buffer(path, sizeof(path), "%s/%s", root, name);
    size_t slash = tb_str_length(path);
    while (slash > tb_str_length(root) && path[slash - 1] != '/')
    {
        slash--;
    }
    slash--;
    if (slash > tb_str_length(root))
    {
        TB_TEST_REQUIRE_UINT(tb_fs_make_directories(TB_LITERAL(tb_path_view){path, slash}), ==,
                             TB_FS_OK);
    }
    TB_TEST_REQUIRE_UINT(tb_fs_write_file(TB_LITERAL(tb_path_view){path, tb_str_length(path)}, text,
                                          tb_str_length(text)),
                         ==, TB_FS_OK);
}

static void session_remove(const char *root, const char *name)
{
    char path[1024] = {0};
    (void)tb_fmt_buffer(path, sizeof(path), "%s/%s", root, name);
    (void)tb_fs_remove(TB_LITERAL(tb_path_view){path, tb_str_length(path)});
}

/* The scripts and directories a require may name, by directory, from a
 * project's directory on disk. */
TB_TEST(script_session, the_files_a_require_may_name)
{
    char root[1024] = {0};
    TB_TEST_REQUIRE_UINT(
        tb_fs_temp_directory(TB_LITERAL(tb_path_view){NULL, 0}, root, sizeof(root)), ==, TB_FS_OK);
    session_write(root, "main.rb", "def main(args) = 0\n");
    session_write(root, "lib/ship.rb", "class Ship; end\n");
    session_write(root, "lib/cli/app.rb", "class App; end\n");
    session_write(root, "lib/notes.txt", "not Ruby\n");
    tb_vfs *vfs = tb_vfs_create(NULL);
    TB_TEST_REQUIRE_UINT(tb_vfs_mount_directory(vfs, "", 0, root, 0), ==, TB_VFS_OK);
    tb_script_config config = TB_SCRIPT_CONFIG_INIT;
    config.vfs = vfs;
    tb_script *script = NULL;
    TB_TEST_REQUIRE_UINT(tb_script_create(&config, &script), ==, TB_SCRIPT_OK);

    session_names names = TB_ZERO;
    TB_TEST_EXPECT_UINT(tb_script_files(script, "", 0, session_collect, &names), ==, TB_SCRIPT_OK);
    TB_TEST_CONTEXT("%s", names.text);
    TB_TEST_EXPECT(session_has(&names, "directory:lib/"));
    TB_TEST_EXPECT(session_has(&names, "file:main"));
    names = TB_LITERAL(session_names) TB_ZERO;
    TB_TEST_EXPECT_UINT(tb_script_files(script, "lib", 3, session_collect, &names), ==,
                        TB_SCRIPT_OK);
    TB_TEST_CONTEXT("%s", names.text);
    TB_TEST_EXPECT(session_has(&names, "file:ship"));
    TB_TEST_EXPECT(session_has(&names, "directory:cli/"));
    TB_TEST_EXPECT(!session_has(&names, "file:notes"));
    TB_TEST_EXPECT_UINT(tb_script_files(script, "nowhere", 7, session_collect, &names), ==,
                        TB_SCRIPT_NOT_FOUND);
    TB_TEST_EXPECT_UINT(tb_script_files(script, "../up", 5, session_collect, &names), ==,
                        TB_SCRIPT_INVALID);
    TB_TEST_EXPECT_UINT(tb_script_files(script, "lib/", 4, session_collect, &names), ==,
                        TB_SCRIPT_INVALID);

    tb_script_destroy(script);
    tb_vfs_destroy(vfs);
    session_remove(root, "lib/cli/app.rb");
    session_remove(root, "lib/cli");
    session_remove(root, "lib/ship.rb");
    session_remove(root, "lib/notes.txt");
    session_remove(root, "lib");
    session_remove(root, "main.rb");
    (void)tb_fs_remove(TB_LITERAL(tb_path_view){root, tb_str_length(root)});
}
