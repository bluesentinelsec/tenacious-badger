/* badger/script.h: script states that read Ruby through a VFS, require one
 * another once, report errors with the VFS name and line of their cause,
 * log through the engine, and reach nothing outside it. */
#include "tb_test.h"

#include "badger/allocator.h"
#include "badger/log.h"
#include "badger/memory.h"
#include "badger/script.h"
#include "badger/str.h"
#include "badger/stream.h"
#include "badger/vfs.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

/* ---------------------------------------------------------------------------
 * A VFS of the test's own files.
 * ------------------------------------------------------------------------- */

typedef struct script_file
{
    const char *name;
    const char *text;
} script_file;

typedef struct script_files
{
    const script_file *files;
    size_t count;
} script_files;

static const script_file *script_find(const script_files *files, const char *name, size_t length)
{
    for (size_t index = 0; index < files->count; index++)
    {
        const char *candidate = files->files[index].name;
        if (tb_str_length(candidate) == length && memcmp(candidate, name, length) == 0)
        {
            return &files->files[index];
        }
    }
    return NULL;
}

static tb_vfs_result script_open(void *state, const char *name, size_t length,
                                 const tb_allocator *allocator, tb_stream *stream)
{
    const script_file *file = script_find(state, name, length);
    if (file == NULL)
    {
        return TB_VFS_NOT_FOUND;
    }
    tb_stream_open_memory(file->text, tb_str_length(file->text), allocator, stream);
    return TB_VFS_OK;
}

static tb_vfs_result script_query(void *state, const char *name, size_t length, tb_vfs_info *info)
{
    const script_file *file = script_find(state, name, length);
    if (file == NULL)
    {
        return TB_VFS_NOT_FOUND;
    }
    *info = (tb_vfs_info){.kind = TB_VFS_FILE, .size = tb_str_length(file->text)};
    return TB_VFS_OK;
}

static tb_vfs_result script_list(void *state, const char *directory, size_t length,
                                 tb_vfs_list_function *function, void *context)
{
    (void)state;
    (void)directory;
    (void)length;
    (void)function;
    (void)context;
    return TB_VFS_NOT_FOUND;
}

static void script_release(void *state)
{
    (void)state;
}

static const tb_vfs_source_functions script_functions = {script_open, script_query, script_list,
                                                         script_release};

static const script_file game_files[] = {
    {"Game/scripts/main.rb", "require 'lib/ship'\n"
                             "require_relative 'helper'\n"
                             "$order << :main\n"},
    {"Game/scripts/lib/ship.rb", "require_relative 'engine'\n"
                                 "$order << :ship\n"
                                 "class Ship\n"
                                 "  def speed = Engine::SPEED\n"
                                 "end\n"},
    {"Game/scripts/lib/engine.rb", "$order << :engine\n"
                                   "module Engine\n"
                                   "  SPEED = 5\n"
                                   "end\n"},
    {"Game/scripts/helper.rb", "$order << :helper\n"
                               "$required_again = require 'lib/ship'\n"},
    {"Game/scripts/count.rb", "$count = ($count || 0) + 1\n"},
    {"Game/scripts/a.rb", "require 'b'\n"},
    {"Game/scripts/b.rb", "require 'a'\n"},
    {"Game/scripts/broken.rb", "x = 1\n"
                               "def oops(\n"},
    {"Game/scripts/raises.rb", "class Turret\n"
                               "  def fire\n"
                               "    missing_method_of_the_turret\n"
                               "  end\n"
                               "end\n"
                               "Turret.new.fire\n"},
    {"Game/scripts/requires_broken.rb", "require 'broken'\n"},
    {"Game/scripts/requires_missing.rb", "begin\n"
                                         "  require 'nowhere'\n"
                                         "rescue LoadError => error\n"
                                         "  $load_error = error.message\n"
                                         "end\n"},
    {"Game/scripts/logs.rb", "Badger.log 'hello', 1\n"
                             "Badger.warn 'careful'\n"
                             "Badger.error 'broken'\n"
                             "print 'a', :b\n"
                             "puts 'one', 'two'\n"
                             "$p_result = p(:x)\n"},
};

static const script_files game = {game_files, sizeof(game_files) / sizeof(game_files[0])};

/* A VFS of the files above, and a state over its scripts directory. */
typedef struct script_fixture
{
    tb_vfs *vfs;
    tb_script *script;
} script_fixture;

static script_fixture script_start(struct tb_log *log, const tb_allocator *allocator)
{
    script_fixture fixture = {tb_vfs_create(NULL), NULL};
    TB_TEST_REQUIRE_UINT(tb_vfs_mount(fixture.vfs, "", 0,
                                      (tb_vfs_source){&script_functions, (void *)&game}, 0),
                         ==, TB_VFS_OK);
    tb_script_config config = TB_SCRIPT_CONFIG_INIT;
    config.vfs = fixture.vfs;
    config.root = "Game/scripts";
    config.log = log;
    config.allocator = allocator;
    TB_TEST_REQUIRE_UINT(tb_script_create(&config, &fixture.script), ==, TB_SCRIPT_OK);
    return fixture;
}

static void script_stop(script_fixture *fixture)
{
    tb_script_destroy(fixture->script);
    tb_vfs_destroy(fixture->vfs);
}

/* Runs Ruby that raises when what it checks is false. */
static void script_expect(tb_script *script, const char *check)
{
    tb_script_result result = tb_script_eval(script, "(check)", check, tb_str_length(check));
    if (result != TB_SCRIPT_OK)
    {
        TB_TEST_CONTEXT("%s: %s", check, tb_script_last_error(script)->message);
    }
    TB_TEST_EXPECT_UINT(result, ==, TB_SCRIPT_OK);
}

/* ---------------------------------------------------------------------------
 * Cases.
 * ------------------------------------------------------------------------- */

/* A state needs a VFS to read scripts from. */
TB_TEST(script, a_state_needs_a_vfs)
{
    tb_script_config config = TB_SCRIPT_CONFIG_INIT;
    tb_script *script = (tb_script *)&config;
    TB_TEST_EXPECT_UINT(tb_script_create(&config, &script), ==, TB_SCRIPT_INVALID);
    TB_TEST_EXPECT(script == NULL);
    tb_script_destroy(NULL);
}

/* Scripts require one another by the root, and beside themselves, each file
 * once, in the order Ruby runs them. */
TB_TEST(script, scripts_require_one_another_once)
{
    script_fixture fixture = script_start(NULL, NULL);
    script_expect(fixture.script, "$order = []");
    TB_TEST_EXPECT_UINT(tb_script_require(fixture.script, "main"), ==, TB_SCRIPT_OK);
    script_expect(fixture.script, "raise $order.inspect unless $order == [:engine, :ship, :helper, "
                                  ":main]");
    script_expect(fixture.script, "raise unless $required_again == false");
    script_expect(fixture.script, "raise unless Ship.new.speed == 5");
    /* ".rb" may be named, and a file is not run again from C either. */
    TB_TEST_EXPECT_UINT(tb_script_require(fixture.script, "count.rb"), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_require(fixture.script, "count"), ==, TB_SCRIPT_OK);
    script_expect(fixture.script, "raise unless $count == 1");
    script_expect(fixture.script, "raise unless require('count') == false");
    script_stop(&fixture);
}

/* A cycle of requires is a LoadError that names every file of it. */
TB_TEST(script, a_require_cycle_is_reported)
{
    script_fixture fixture = script_start(NULL, NULL);
    TB_TEST_EXPECT_UINT(tb_script_require(fixture.script, "a"), ==, TB_SCRIPT_RAISED);
    const tb_script_error *error = tb_script_last_error(fixture.script);
    TB_TEST_EXPECT_STRING(error->class_name, ==, "LoadError");
    TB_TEST_EXPECT_STRING(error->message, ==,
                          "require cycle: Game/scripts/a.rb -> Game/scripts/b.rb -> "
                          "Game/scripts/a.rb");
    /* Neither file counts as required: the cycle is reported again. */
    TB_TEST_EXPECT_UINT(tb_script_require(fixture.script, "b"), ==, TB_SCRIPT_RAISED);
    script_stop(&fixture);
}

/* A source that does not compile says where, by its VFS name and line. */
TB_TEST(script, a_syntax_error_names_its_file_and_line)
{
    script_fixture fixture = script_start(NULL, NULL);
    TB_TEST_EXPECT_UINT(tb_script_require(fixture.script, "broken"), ==, TB_SCRIPT_SYNTAX_ERROR);
    const tb_script_error *error = tb_script_last_error(fixture.script);
    TB_TEST_EXPECT_STRING(error->class_name, ==, "SyntaxError");
    TB_TEST_EXPECT_STRING(error->file, ==, "Game/scripts/broken.rb");
    TB_TEST_EXPECT_INT(error->line, >=, 2);
    TB_TEST_EXPECT(error->message[0] != '\0');
    /* Required by a script, it raises SyntaxError there, with the place. */
    TB_TEST_EXPECT_UINT(tb_script_require(fixture.script, "requires_broken"), ==,
                        TB_SCRIPT_RAISED);
    TB_TEST_EXPECT_STRING(tb_script_last_error(fixture.script)->class_name, ==, "SyntaxError");
    TB_TEST_EXPECT(tb_str_starts_with(tb_script_last_error(fixture.script)->message,
                                      "Game/scripts/broken.rb:"));
    script_stop(&fixture);
}

/* What a script raises and does not rescue comes back with its class, its
 * message, and a backtrace whose frames name the VFS file and line. */
TB_TEST(script, an_uncaught_exception_has_a_backtrace_of_vfs_names)
{
    script_fixture fixture = script_start(NULL, NULL);
    TB_TEST_EXPECT_UINT(tb_script_require(fixture.script, "raises"), ==, TB_SCRIPT_RAISED);
    const tb_script_error *error = tb_script_last_error(fixture.script);
    TB_TEST_EXPECT_STRING(error->class_name, ==, "NoMethodError");
    TB_TEST_EXPECT(tb_str_find(error->message, 0, TB_STR_END, "missing_method_of_the_turret") !=
                   TB_STR_NOT_FOUND);
    TB_TEST_EXPECT_STRING(error->file, ==, "Game/scripts/raises.rb");
    TB_TEST_EXPECT_INT(error->line, ==, 3);
    TB_TEST_EXPECT(tb_str_starts_with(error->backtrace, "Game/scripts/raises.rb:3"));
    TB_TEST_EXPECT(tb_str_find(error->backtrace, 0, TB_STR_END, "Game/scripts/raises.rb:6") !=
                   TB_STR_NOT_FOUND);
    /* The state goes on after an error, and the error clears. */
    script_expect(fixture.script, "1 + 1");
    TB_TEST_EXPECT_UINT(tb_script_last_error(fixture.script)->result, ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_STRING(tb_script_last_error(fixture.script)->message, ==, "");
    script_stop(&fixture);
}

/* A script that is not there is NOT_FOUND from C and a LoadError in Ruby; a
 * name that climbs out of the VFS is refused. */
TB_TEST(script, a_missing_or_invalid_script_is_refused)
{
    script_fixture fixture = script_start(NULL, NULL);
    TB_TEST_EXPECT_UINT(tb_script_require(fixture.script, "nowhere"), ==, TB_SCRIPT_NOT_FOUND);
    TB_TEST_EXPECT_STRING(tb_script_last_error(fixture.script)->class_name, ==, "LoadError");
    TB_TEST_EXPECT_STRING(tb_script_last_error(fixture.script)->file, ==, "Game/scripts/nowhere.rb");
    TB_TEST_EXPECT_UINT(tb_script_require(fixture.script, "requires_missing"), ==, TB_SCRIPT_OK);
    script_expect(fixture.script, "raise unless $load_error.include?('Game/scripts/nowhere.rb')");
    TB_TEST_EXPECT_UINT(tb_script_require(fixture.script, "../../../outside"), ==,
                        TB_SCRIPT_INVALID);
    script_expect(fixture.script, "begin; require '../../../x'; raise; rescue LoadError; end");
    script_stop(&fixture);
}

/* Source that is not a file runs under the name it is given. */
TB_TEST(script, evaluated_source_is_named_in_its_errors)
{
    script_fixture fixture = script_start(NULL, NULL);
    static const char source[] = "\n\nraise ArgumentError, 'from the console'";
    TB_TEST_EXPECT_UINT(tb_script_eval(fixture.script, "(console)", source, sizeof(source) - 1),
                        ==, TB_SCRIPT_RAISED);
    const tb_script_error *error = tb_script_last_error(fixture.script);
    TB_TEST_EXPECT_STRING(error->class_name, ==, "ArgumentError");
    TB_TEST_EXPECT_STRING(error->message, ==, "from the console");
    TB_TEST_EXPECT_STRING(error->file, ==, "(console)");
    TB_TEST_EXPECT_INT(error->line, ==, 3);
    TB_TEST_EXPECT_UINT(tb_script_eval(fixture.script, "(empty)", NULL, 0), ==, TB_SCRIPT_OK);
    script_stop(&fixture);
}

/* A script reaches no file, stream, process or eval: the runtime carries
 * none of the gems that would let it. */
TB_TEST(script, scripts_reach_nothing_outside_the_engine)
{
    script_fixture fixture = script_start(NULL, NULL);
    script_expect(fixture.script, "raise 'File' if Object.const_defined?(:File)");
    script_expect(fixture.script, "raise 'IO' if Object.const_defined?(:IO)");
    script_expect(fixture.script, "raise 'Dir' if Object.const_defined?(:Dir)");
    script_expect(fixture.script, "raise 'Socket' if Object.const_defined?(:Socket)");
    script_expect(fixture.script, "raise 'Time' if Object.const_defined?(:Time)");
    script_expect(fixture.script, "raise 'Random' if Object.const_defined?(:Random)");
    script_expect(fixture.script, "raise 'system' if respond_to?(:system, true)");
    script_expect(fixture.script, "raise 'exec' if respond_to?(:exec, true)");
    script_expect(fixture.script, "raise 'spawn' if respond_to?(:spawn, true)");
    script_expect(fixture.script, "raise 'open' if respond_to?(:open, true)");
    script_expect(fixture.script, "raise 'eval' if respond_to?(:eval, true)");
    script_expect(fixture.script, "raise 'exit' if respond_to?(:exit, true)");
    script_expect(fixture.script, "begin; `ls`; raise 'backtick'; rescue NoMethodError; end");
    script_expect(fixture.script, "raise 'ENV' if Object.const_defined?(:ENV)");
    script_stop(&fixture);
}

/* What scripts log arrives in the engine's log, under "script". */
typedef struct script_log_capture
{
    char text[1024];
    size_t length;
    size_t records;
    size_t warnings;
    size_t errors;
    bool wrong_category;
} script_log_capture;

static bool script_capture_write(void *context, const tb_log_record *record)
{
    script_log_capture *capture = context;
    if (!tb_str_equal(record->category, "script"))
    {
        capture->wrong_category = true;
    }
    capture->records += 1;
    capture->warnings += record->level == TB_LOG_WARNING ? 1 : 0;
    capture->errors += record->level == TB_LOG_ERROR ? 1 : 0;
    if (record->length + 1 < sizeof(capture->text) - capture->length)
    {
        memcpy(capture->text + capture->length, record->message, record->length);
        capture->length += record->length;
        capture->text[capture->length++] = '|';
        capture->text[capture->length] = '\0';
    }
    return true;
}

TB_TEST(script, scripts_log_through_the_engine)
{
    script_log_capture capture = {0};
    tb_log *log = tb_log_create();
    tb_log_config config = {TB_LOG_TRACE, NULL, script_capture_write, NULL, &capture};
    TB_TEST_REQUIRE_UINT(tb_log_configure(log, &config), ==, TB_LOG_OK);
    script_fixture fixture = script_start(log, NULL);
    TB_TEST_EXPECT_UINT(tb_script_require(fixture.script, "logs"), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_STRING(capture.text, ==, "hello 1|careful|broken|ab|one\ntwo|:x|");
    TB_TEST_EXPECT_UINT(capture.records, ==, 6);
    TB_TEST_EXPECT_UINT(capture.warnings, ==, 1);
    TB_TEST_EXPECT_UINT(capture.errors, ==, 1);
    TB_TEST_EXPECT(!capture.wrong_category);
    script_expect(fixture.script, "raise unless $p_result == :x");
    script_expect(fixture.script, "raise unless p(1, 2) == [1, 2] && p.nil?");
    script_stop(&fixture);
    (void)tb_log_destroy(log);

    /* With no log, what scripts print goes nowhere. */
    script_fixture quiet = script_start(NULL, NULL);
    TB_TEST_EXPECT_UINT(tb_script_require(quiet.script, "logs"), ==, TB_SCRIPT_OK);
    script_stop(&quiet);
}

/* An allocator that counts what the state takes and can refuse. */
typedef struct script_counting
{
    size_t live;
    size_t calls;
    size_t refuse_after;
} script_counting;

static void *script_counting_function(void *context, void *memory, size_t old_size,
                                      size_t new_size, size_t alignment)
{
    script_counting *counting = context;
    tb_allocator heap = tb_allocator_heap();
    if (new_size == 0)
    {
        counting->live -= 1;
        return heap.function(heap.context, memory, old_size, 0, alignment);
    }
    counting->calls += 1;
    if (counting->refuse_after != 0 && counting->calls > counting->refuse_after)
    {
        return NULL;
    }
    void *block = heap.function(heap.context, memory, old_size, new_size, alignment);
    if (block != NULL && memory == NULL)
    {
        counting->live += 1;
    }
    return block;
}

/* A state takes all its memory from its allocator, and gives it all back. */
TB_TEST(script, a_state_uses_its_allocator)
{
    script_counting counting = {0};
    tb_allocator allocator = {script_counting_function, &counting};
    script_fixture fixture = script_start(NULL, &allocator);
    TB_TEST_EXPECT_UINT(counting.live, >, 100);
    script_expect(fixture.script, "$order = []");
    TB_TEST_EXPECT_UINT(tb_script_require(fixture.script, "main"), ==, TB_SCRIPT_OK);
    script_stop(&fixture);
    TB_TEST_EXPECT_UINT(counting.live, ==, 0);
}

/* A state that cannot get the memory to start reports it, and leaks nothing;
 * a script that runs out of memory raises NoMemoryError and the state goes on. */
TB_TEST(script, running_out_of_memory_is_reported)
{
    tb_vfs *vfs = tb_vfs_create(NULL);
    tb_script_config config = TB_SCRIPT_CONFIG_INIT;
    config.vfs = vfs;
    for (size_t limit = 1; limit < 4000; limit += 97)
    {
        script_counting counting = {.refuse_after = limit};
        tb_allocator allocator = {script_counting_function, &counting};
        config.allocator = &allocator;
        tb_script *script = NULL;
        tb_script_result result = tb_script_create(&config, &script);
        TB_TEST_CONTEXT("refused after %zu", limit);
        if (result == TB_SCRIPT_OK)
        {
            tb_script_destroy(script);
        }
        else
        {
            TB_TEST_EXPECT_UINT(result, ==, TB_SCRIPT_NO_MEMORY);
            TB_TEST_EXPECT(script == NULL);
        }
        TB_TEST_EXPECT_UINT(counting.live, ==, 0);
    }
    script_counting counting = {0};
    tb_allocator allocator = {script_counting_function, &counting};
    config.allocator = &allocator;
    tb_script *script = NULL;
    TB_TEST_REQUIRE_UINT(tb_script_create(&config, &script), ==, TB_SCRIPT_OK);
    counting.refuse_after = counting.calls + 50;
    static const char greedy[] = "a = []; loop { a << ('x' * 1000) }";
    TB_TEST_EXPECT_UINT(tb_script_eval(script, "(greedy)", greedy, sizeof(greedy) - 1), ==,
                        TB_SCRIPT_NO_MEMORY);
    TB_TEST_EXPECT_STRING(tb_script_last_error(script)->class_name, ==, "NoMemoryError");
    counting.refuse_after = 0;
    static const char after[] = "1 + 1";
    TB_TEST_EXPECT_UINT(tb_script_eval(script, "(after)", after, sizeof(after) - 1), ==,
                        TB_SCRIPT_OK);
    tb_script_destroy(script);
    TB_TEST_EXPECT_UINT(counting.live, ==, 0);
    tb_vfs_destroy(vfs);
}

TB_TEST(script, results_have_names)
{
    TB_TEST_EXPECT_STRING(tb_script_result_name(TB_SCRIPT_OK), ==, "ok");
    TB_TEST_EXPECT_STRING(tb_script_result_name(TB_SCRIPT_INVALID), ==, "invalid");
    TB_TEST_EXPECT_STRING(tb_script_result_name(TB_SCRIPT_NOT_FOUND), ==, "not found");
    TB_TEST_EXPECT_STRING(tb_script_result_name(TB_SCRIPT_INPUT_FAILED), ==, "input failed");
    TB_TEST_EXPECT_STRING(tb_script_result_name(TB_SCRIPT_SYNTAX_ERROR), ==, "syntax error");
    TB_TEST_EXPECT_STRING(tb_script_result_name(TB_SCRIPT_RAISED), ==, "raised");
    TB_TEST_EXPECT_STRING(tb_script_result_name(TB_SCRIPT_NO_MEMORY), ==, "no memory");
    TB_TEST_EXPECT_STRING(tb_script_result_name((tb_script_result)99), ==, "unknown result");
}
