/* mruby's own Ruby test suites (tests/data/mruby), run against the engine's
 * runtime: the evidence that the engine's changes to mruby keep the language
 * what it was. Each file runs in a state of its own, after upstream's
 * assertion library, as upstream's mrbtest runs them; a file passes when no
 * assertion fails and no exception escapes.
 *
 * Each suite runs again as the Ruby formatter writes it (badger/ruby_format.h):
 * the suites use every form of the language, and their passing when
 * rewritten is the evidence, beyond the formatter's own comparison of
 * programs, that its rewrites keep what a program does. */
#include "badger/test.h"
#include "mruby_suite.h"
#include "test_data.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/ruby_format.h"
#include "badger/str.h"

#include <mruby.h>
#include <mruby/array.h>
#include <mruby/compile.h>
#include <mruby/string.h>
#include <mruby/variable.h>

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

extern const tb_test_file tb_mruby_core_files[];
extern const size_t tb_mruby_core_files_count;
extern const tb_test_file tb_mruby_gem_files[];
extern const size_t tb_mruby_gem_files_count;
extern const tb_test_file tb_mruby_support_files[];
extern const size_t tb_mruby_support_files_count;
extern const tb_test_file tb_mruby_engine_files[];
extern const size_t tb_mruby_engine_files_count;

/* Floats compare equal within this, as upstream's driver sets it for doubles. */
#define TB_MRUBY_FLOAT_TOLERANCE 1e-10

/* What a file printed, kept to be shown if it fails. */
typedef struct tb_mruby_output
{
    char *bytes;
    size_t length;
    size_t capacity;
} tb_mruby_output;

static void tb_mruby_output_append(tb_mruby_output *output, const char *bytes, size_t length)
{
    TB_ASSERT(output->length <= output->capacity);
    if (length > output->capacity - output->length)
    {
        size_t needed = output->length + length;
        size_t capacity = output->capacity == 0 ? 256 : output->capacity;
        while (capacity < needed)
        {
            TB_ASSERT(capacity <= SIZE_MAX / 2);
            capacity *= 2;
        }
        output->bytes = (char *)tb_realloc(output->bytes, capacity);
        output->capacity = capacity;
    }
    memcpy(output->bytes + output->length, bytes, length);
    output->length += length;
}

/* t_print(*objects): the suites' print, into the file's output. */
static mrb_value tb_mruby_t_print(mrb_state *mrb, mrb_value self)
{
    (void)self;
    const mrb_value *values = NULL;
    mrb_int count = 0;
    mrb_get_args(mrb, "*!", &values, &count);
    tb_mruby_output *output = (tb_mruby_output *)mrb->ud;
    int arena = mrb_gc_arena_save(mrb);
    for (mrb_int index = 0; index < count; index++)
    {
        mrb_value text = mrb_obj_as_string(mrb, values[index]);
        tb_mruby_output_append(output, RSTRING_PTR(text), (size_t)RSTRING_LEN(text));
        mrb_gc_arena_restore(mrb, arena);
    }
    return mrb_nil_value();
}

/* Whether text matches a pattern in which `*` matches any run of bytes and
 * `?` any one byte: what the suites' assert_match patterns use. */
static bool tb_mruby_glob(const char *pattern, size_t pattern_length, const char *text,
                          size_t text_length)
{
    size_t p = 0;
    size_t t = 0;
    size_t star = SIZE_MAX;
    size_t resume = 0;
    while (t < text_length)
    {
        if (p < pattern_length && (pattern[p] == '?' || pattern[p] == text[t]))
        {
            p++;
            t++;
        }
        else if (p < pattern_length && pattern[p] == '*')
        {
            star = p;
            p++;
            resume = t;
        }
        else if (star != SIZE_MAX)
        {
            p = star + 1;
            resume++;
            t = resume;
        }
        else
        {
            return false;
        }
    }
    while (p < pattern_length && pattern[p] == '*')
    {
        p++;
    }
    return p == pattern_length;
}

/* _str_match?(pattern, string). */
static mrb_value tb_mruby_str_match(mrb_state *mrb, mrb_value self)
{
    (void)self;
    const char *pattern = NULL;
    mrb_int pattern_length = 0;
    const char *text = NULL;
    mrb_int text_length = 0;
    mrb_get_args(mrb, "ss", &pattern, &pattern_length, &text, &text_length);
    return mrb_bool_value(
        tb_mruby_glob(pattern, (size_t)pattern_length, text, (size_t)text_length));
}

static void tb_mruby_define_driver(mrb_state *mrb)
{
    mrb_define_method(mrb, mrb->kernel_module, "t_print", tb_mruby_t_print, MRB_ARGS_ANY());
    mrb_define_method(mrb, mrb->kernel_module, "_str_match?", tb_mruby_str_match, MRB_ARGS_REQ(2));
    struct RClass *mrbtest = mrb_define_module(mrb, "Mrbtest");
    mrb_define_const(mrb, mrbtest, "FLOAT_TOLERANCE",
                     mrb_float_value(mrb, TB_MRUBY_FLOAT_TOLERANCE));
    tb_mruby_test_define_vformat(mrb);
}

/* Which state a suite runs in. Upstream runs the core's suite in a state of
 * the core alone, since gems change some of the core's methods, and each
 * gem's in a state that has it. */
typedef enum tb_mruby_suite_state
{
    TB_MRUBY_SUITE_CORE,
    TB_MRUBY_SUITE_GEMS,
} tb_mruby_suite_state;

/* A file that passes with no assertion run: it tests what mruby's core
 * leaves out, and upstream's own run of it counts nothing either. */
static bool tb_mruby_tests_nothing(const char *name)
{
    /* Regexp is not part of mruby's core; its test is commented out upstream. */
    return tb_str_equal(name, "core/regexperror.rb");
}

/* Compile and run a file; false when an exception escaped it. */
static bool tb_mruby_run(mrb_state *mrb, const char *name, const tb_test_file *file)
{
    mrb_ccontext *context = mrb_ccontext_new(mrb);
    mrb_ccontext_filename(mrb, context, name);
    (void)mrb_load_nstring_cxt(mrb, (const char *)file->bytes, file->length, context);
    mrb_ccontext_free(mrb, context);
    return mrb->exc == NULL;
}

static mrb_int tb_mruby_counter(mrb_state *mrb, const char *name)
{
    mrb_value value = mrb_gv_get(mrb, mrb_intern_cstr(mrb, name));
    return mrb_integer_p(value) ? mrb_integer(value) : 0;
}

static void tb_mruby_report_exception(mrb_state *mrb, const char *name)
{
    mrb_value exception = mrb_obj_value(mrb->exc);
    mrb->exc = NULL;
    mrb_value text = mrb_inspect(mrb, exception);
    tb_fmt_print_error("%s: an exception escaped: %.*s\n", name, (int)RSTRING_LEN(text),
                       RSTRING_PTR(text));
}

/* Runs one file of a suite in a new state; returns whether it passed. */
static bool tb_mruby_run_suite_file(const char *suite, tb_mruby_suite_state state,
                                    const tb_test_file *file)
{
    mrb_value activity = TB_ZERO;
    mrb_int failed = 0;
    mrb_int passed_count = 0;
    const tb_test_file *const assert_rb = &tb_mruby_support_files[0];
    bool passed = false;
    tb_mruby_output output = {0};
    char *name = tb_fmt_string(NULL, "%s/%s", suite, file->name);
    mrb_state *mrb =
        state == TB_MRUBY_SUITE_CORE ? mrb_open_core(mrb_default_allocf, NULL) : mrb_open();
    TB_TEST_REQUIRE(mrb != NULL);
    mrb->ud = &output;
    tb_mruby_define_driver(mrb);
    if (state == TB_MRUBY_SUITE_GEMS)
    {
        tb_mruby_test_define_fiber(mrb);
        tb_mruby_test_define_gem_helpers(mrb);
    }
    if (!tb_mruby_run(mrb, "support/assert.rb", assert_rb))
    {
        tb_mruby_report_exception(mrb, "support/assert.rb");
        goto cleanup;
    }
    if (!tb_mruby_run(mrb, name, file))
    {
        tb_mruby_report_exception(mrb, name);
        goto cleanup;
    }
    failed = tb_mruby_counter(mrb, "$ko_test") + tb_mruby_counter(mrb, "$kill_test");
    passed_count = tb_mruby_counter(mrb, "$ok_test");
    /* The fiber suite's record of a fiber left running when it should not be. */
    activity = mrb_gv_get(mrb, mrb_intern_lit(mrb, "$fiber_test_activity"));
    if (mrb_test(activity))
    {
        failed += 1;
    }
    if (failed != 0 || (passed_count == 0 && !tb_mruby_tests_nothing(name)))
    {
        mrb_value asserts = mrb_gv_get(mrb, mrb_intern_lit(mrb, "$asserts"));
        tb_fmt_print_error("%s: %d assertion(s) failed, %d passed\n", name, (int)failed,
                           (int)passed_count);
        if (mrb_array_p(asserts))
        {
            for (mrb_int index = 0; index < RARRAY_LEN(asserts); index++)
            {
                mrb_value message = mrb_obj_as_string(mrb, RARRAY_PTR(asserts)[index]);
                tb_fmt_print_error("%.*s\n", (int)RSTRING_LEN(message), RSTRING_PTR(message));
            }
        }
        tb_fmt_print_error("%.*s\n", (int)output.length, output.bytes);
        goto cleanup;
    }
    passed = true;
cleanup:
    mrb_close(mrb);
    tb_free(output.bytes);
    tb_str_free(NULL, name);
    return passed;
}

/* How a suite's files run: as they are, or as the formatter writes them. */
typedef enum tb_mruby_suite_source
{
    TB_MRUBY_SUITE_AS_WRITTEN,
    TB_MRUBY_SUITE_FORMATTED,
} tb_mruby_suite_source;

static void tb_mruby_run_suite(const char *suite, tb_mruby_suite_state state,
                               const tb_test_file *files, size_t count,
                               tb_mruby_suite_source source)
{
    TB_TEST_REQUIRE_UINT(count, >, 0);
    TB_TEST_REQUIRE_UINT(tb_mruby_support_files_count, ==, 1);
    for (size_t index = 0; index < count; index++)
    {
        tb_test_file file = files[index];
        tb_ruby_format_output *output = NULL;
        if (source == TB_MRUBY_SUITE_FORMATTED)
        {
            /* A file the formatter refuses, such as one that tests a syntax
             * error, runs as it is: the output's text is the source. */
            (void)tb_ruby_format_source(file.name, (const char *)file.bytes, file.length, &output);
            size_t length = 0;
            file.bytes = (const unsigned char *)tb_ruby_format_text(output, &length);
            file.length = length;
        }
        bool passed = tb_mruby_run_suite_file(suite, state, &file);
        if (!passed)
        {
            tb_fmt_print_error("failed: %s/%s%s\n", suite, files[index].name,
                               source == TB_MRUBY_SUITE_FORMATTED ? ", formatted" : "");
        }
        TB_TEST_EXPECT(passed);
        tb_ruby_format_destroy(output);
    }
}

/* The core's suite: the language and its built-in classes. */
TB_TEST(mruby_suite, the_core_passes_its_own_tests)
{
    tb_mruby_run_suite("core", TB_MRUBY_SUITE_CORE, tb_mruby_core_files, tb_mruby_core_files_count,
                       TB_MRUBY_SUITE_AS_WRITTEN);
}

/* The suite of each gem the engine carries. */
TB_TEST(mruby_suite, every_gem_passes_its_own_tests)
{
    tb_mruby_run_suite("gems", TB_MRUBY_SUITE_GEMS, tb_mruby_gem_files, tb_mruby_gem_files_count,
                       TB_MRUBY_SUITE_AS_WRITTEN);
}

/* The engine's own tests of its runtime (tests/data/mruby/engine), in
 * upstream's form: what the engine changed, and what upstream's suites leave
 * unrun. */
TB_TEST(mruby_suite, the_engine_tests_of_the_runtime_pass)
{
    tb_mruby_run_suite("engine", TB_MRUBY_SUITE_GEMS, tb_mruby_engine_files,
                       tb_mruby_engine_files_count, TB_MRUBY_SUITE_AS_WRITTEN);
}

/* Each suite again, as the Ruby formatter rewrites and lays it out. */
TB_TEST(mruby_suite, the_core_passes_its_own_tests_formatted)
{
    tb_mruby_run_suite("core", TB_MRUBY_SUITE_CORE, tb_mruby_core_files, tb_mruby_core_files_count,
                       TB_MRUBY_SUITE_FORMATTED);
}

TB_TEST(mruby_suite, every_gem_passes_its_own_tests_formatted)
{
    tb_mruby_run_suite("gems", TB_MRUBY_SUITE_GEMS, tb_mruby_gem_files, tb_mruby_gem_files_count,
                       TB_MRUBY_SUITE_FORMATTED);
}

TB_TEST(mruby_suite, the_engine_tests_of_the_runtime_pass_formatted)
{
    tb_mruby_run_suite("engine", TB_MRUBY_SUITE_GEMS, tb_mruby_engine_files,
                       tb_mruby_engine_files_count, TB_MRUBY_SUITE_FORMATTED);
}
