/* badger/ruby_format.h: Ruby laid out in one fixed layout. Golden pairs show
 * the layout; the other cases show what the formatter promises around it:
 * comments kept, idempotence, programs unchanged, sources it refuses left as
 * they are, and the style rules it reports. */
#include "tb_test.h"
#include "test_data.h"

#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/ruby_format.h"
#include "badger/str.h"

#include "ruby_format/ruby_format_internal.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

extern const tb_test_file tb_ruby_format_inputs[];
extern const size_t tb_ruby_format_inputs_count;
extern const tb_test_file tb_ruby_format_expected[];
extern const size_t tb_ruby_format_expected_count;

/* Formats text, which must succeed, and returns the output. */
static tb_ruby_format_output *format_ok(const char *file, const char *text, size_t length)
{
    tb_ruby_format_output *output = NULL;
    tb_ruby_format_result result = tb_ruby_format_source(file, text, length, &output);
    TB_TEST_REQUIRE_POINTER(output, !=, NULL);
    if (result != TB_RUBY_FORMAT_OK)
    {
        for (size_t index = 0; index < tb_ruby_format_diagnostic_count(output); index++)
        {
            const tb_ruby_format_diagnostic *diagnostic =
                tb_ruby_format_diagnostic_at(output, index);
            tb_fmt_print("%s:%u: %s: %s\n", diagnostic->file, (unsigned)diagnostic->line,
                         diagnostic->rule, diagnostic->message);
        }
        TB_TEST_FAIL("%s: %s", file, tb_ruby_format_result_name(result));
    }
    return output;
}

static const char *format_text(const tb_ruby_format_output *output)
{
    size_t length = 0;
    return tb_ruby_format_text(output, &length);
}

/* Whether the output has a diagnostic of the rule. */
static bool has_rule(const tb_ruby_format_output *output, const char *rule)
{
    for (size_t index = 0; index < tb_ruby_format_diagnostic_count(output); index++)
    {
        if (tb_str_equal(tb_ruby_format_diagnostic_at(output, index)->rule, rule))
        {
            return true;
        }
    }
    return false;
}

/* Prints where two texts first differ, so that a failing golden pair says why. */
static void print_difference(const char *name, const char *actual, const char *expected)
{
    size_t line = 1;
    size_t offset = 0;
    while (actual[offset] != '\0' && actual[offset] == expected[offset])
    {
        if (actual[offset] == '\n')
        {
            line++;
        }
        offset++;
    }
    tb_fmt_print("%s: line %u differs.\n--- formatted:\n%s\n--- expected:\n%s\n", name,
                 (unsigned)line, actual, expected);
}

/* ---------------------------------------------------------------------------
 * Golden pairs: tests/data/ruby_format/<name>.input formats to <name>.expected,
 * which is its own layout, and both are the same program.
 * ------------------------------------------------------------------------- */

static const tb_test_file *find_expected(const char *input_name)
{
    size_t stem = tb_str_length(input_name) - tb_str_length(".input");
    for (size_t index = 0; index < tb_ruby_format_expected_count; index++)
    {
        const char *name = tb_ruby_format_expected[index].name;
        if (tb_str_length(name) == stem + tb_str_length(".expected") &&
            memcmp(name, input_name, stem) == 0)
        {
            return &tb_ruby_format_expected[index];
        }
    }
    return NULL;
}

TB_TEST(ruby_format, every_golden_input_formats_to_its_expected_layout)
{
    TB_TEST_REQUIRE_UINT(tb_ruby_format_inputs_count, >=, 8);
    for (size_t index = 0; index < tb_ruby_format_inputs_count; index++)
    {
        const tb_test_file *input = &tb_ruby_format_inputs[index];
        const tb_test_file *expected = find_expected(input->name);
        TB_TEST_REQUIRE_POINTER(expected, !=, NULL);
        tb_ruby_format_output *output =
            format_ok(input->name, (const char *)input->bytes, input->length);
        size_t length = 0;
        const char *text = tb_ruby_format_text(output, &length);
        bool equal = length == expected->length && memcmp(text, expected->bytes, length) == 0;
        if (!equal)
        {
            print_difference(input->name, text, (const char *)expected->bytes);
        }
        TB_TEST_EXPECT(equal);
        TB_TEST_EXPECT(tb_rf_same_program((const char *)input->bytes, input->length, text, length));
        tb_ruby_format_destroy(output);
    }
}

TB_TEST(ruby_format, every_expected_layout_is_left_as_it_is)
{
    for (size_t index = 0; index < tb_ruby_format_expected_count; index++)
    {
        const tb_test_file *expected = &tb_ruby_format_expected[index];
        tb_ruby_format_output *output =
            format_ok(expected->name, (const char *)expected->bytes, expected->length);
        if (tb_ruby_format_changed(output))
        {
            print_difference(expected->name, format_text(output), (const char *)expected->bytes);
        }
        TB_TEST_EXPECT(!tb_ruby_format_changed(output));
        tb_ruby_format_destroy(output);
    }
}

/* ---------------------------------------------------------------------------
 * The layout's promises.
 * ------------------------------------------------------------------------- */

TB_TEST(ruby_format, comments_keep_their_text_and_their_order)
{
    static const char source[] = "# The file's first comment.\n"
                                 "x = 1   # after code, with spaces before\n"
                                 "  # alone, indented wrongly\n"
                                 "if x == 1 # after a condition\n"
                                 "  # in a body\n"
                                 "y = 2\n"
                                 "        # before else\n"
                                 "else\n"
                                 "y = 3\n"
                                 "end # after end\n"
                                 "# the last\n";
    static const char expected[] = "# The file's first comment.\n"
                                   "x = 1 # after code, with spaces before\n"
                                   "# alone, indented wrongly\n"
                                   "if x == 1 # after a condition\n"
                                   "  # in a body\n"
                                   "  y = 2\n"
                                   "  # before else\n"
                                   "else\n"
                                   "  y = 3\n"
                                   "end # after end\n"
                                   "# the last\n";
    tb_ruby_format_output *output = format_ok("comments.rb", source, sizeof(source) - 1);
    TB_TEST_EXPECT_STRING(format_text(output), ==, expected);
    tb_ruby_format_destroy(output);
}

TB_TEST(ruby_format, a_formatted_source_is_unchanged)
{
    static const char source[] = "def ready\n  @cooldown = 0.0\nend\n";
    tb_ruby_format_output *output = format_ok("ready.rb", source, sizeof(source) - 1);
    TB_TEST_EXPECT(!tb_ruby_format_changed(output));
    TB_TEST_EXPECT_STRING(format_text(output), ==, source);
    TB_TEST_EXPECT_UINT(tb_ruby_format_diagnostic_count(output), ==, 0);
    tb_ruby_format_destroy(output);
}

TB_TEST(ruby_format, an_empty_source_stays_empty)
{
    tb_ruby_format_output *output = format_ok("empty.rb", NULL, 0);
    size_t length = 1;
    (void)tb_ruby_format_text(output, &length);
    TB_TEST_EXPECT_UINT(length, ==, 0);
    TB_TEST_EXPECT(!tb_ruby_format_changed(output));
    tb_ruby_format_destroy(output);

    static const char blank[] = "\n\n  \n";
    output = format_ok("blank.rb", blank, sizeof(blank) - 1);
    (void)tb_ruby_format_text(output, &length);
    TB_TEST_EXPECT_UINT(length, ==, 0);
    TB_TEST_EXPECT(tb_ruby_format_changed(output));
    tb_ruby_format_destroy(output);
}

TB_TEST(ruby_format, windows_line_endings_become_newlines)
{
    static const char source[] = "x = 1\r\ny = \"a\\r\\n\"\r\n";
    tb_ruby_format_output *output = format_ok("crlf.rb", source, sizeof(source) - 1);
    TB_TEST_EXPECT_STRING(format_text(output), ==, "x = 1\ny = \"a\\r\\n\"\n");
    TB_TEST_EXPECT(tb_ruby_format_changed(output));
    tb_ruby_format_destroy(output);
}

TB_TEST(ruby_format, a_program_that_reads_its_lines_keeps_them)
{
    /* Moving a line would change what __LINE__ gives, so only spacing and
     * indentation change, and the semicolon and blank lines stay. */
    static const char source[] = "def where\n"
                                 "x=1 ; y = 2\n"
                                 "\n"
                                 "\n"
                                 "\n"
                                 "return __LINE__\n"
                                 "end\n";
    static const char expected[] = "def where\n"
                                   "  x = 1; y = 2\n"
                                   "\n"
                                   "\n"
                                   "\n"
                                   "  return __LINE__\n"
                                   "end\n";
    tb_ruby_format_output *output = format_ok("where.rb", source, sizeof(source) - 1);
    TB_TEST_EXPECT_STRING(format_text(output), ==, expected);
    tb_ruby_format_destroy(output);
}

TB_TEST(ruby_format, a_brace_block_that_do_would_change_keeps_its_braces)
{
    /* do would give the block to puts, not to map. */
    static const char source[] = "puts [1, 2].map { |x| x * 2 }\n";
    tb_ruby_format_output *output = format_ok("puts.rb", source, sizeof(source) - 1);
    TB_TEST_EXPECT_STRING(format_text(output), ==, source);
    TB_TEST_EXPECT(has_rule(output, "brace-block"));
    TB_TEST_EXPECT(has_rule(output, "call-parentheses"));
    TB_TEST_EXPECT(
        tb_rf_same_program(source, sizeof(source) - 1, format_text(output), sizeof(source) - 1));
    tb_ruby_format_destroy(output);
}

TB_TEST(ruby_format, the_same_program_check_tells_programs_apart)
{
    static const char sum[] = "x = a + b\n";
    static const char spaced[] = "x  =  a+b\n\n\n";
    static const char difference[] = "x = a - b\n";
    static const char other_name[] = "y = a + b\n";
    TB_TEST_EXPECT(tb_rf_same_program(sum, sizeof(sum) - 1, spaced, sizeof(spaced) - 1));
    TB_TEST_EXPECT(!tb_rf_same_program(sum, sizeof(sum) - 1, difference, sizeof(difference) - 1));
    TB_TEST_EXPECT(!tb_rf_same_program(sum, sizeof(sum) - 1, other_name, sizeof(other_name) - 1));
    TB_TEST_EXPECT(!tb_rf_same_program(sum, sizeof(sum) - 1, "x = (", 5));
    /* The block's do binds to puts; its braces to map. */
    static const char braces[] = "puts [1].map { |x| x }\n";
    static const char block_of_puts[] = "puts [1].map do |x| x end\n";
    TB_TEST_EXPECT(
        !tb_rf_same_program(braces, sizeof(braces) - 1, block_of_puts, sizeof(block_of_puts) - 1));
    /* Literals of every kind in the pool. */
    static const char literals[] = "a = 1.5\nb = 4000000000\nc = \"text\"\nd = 70000\n";
    static const char other_float[] = "a = 2.5\nb = 4000000000\nc = \"text\"\nd = 70000\n";
    static const char other_big[] = "a = 1.5\nb = 4000000001\nc = \"text\"\nd = 70000\n";
    static const char other_string[] = "a = 1.5\nb = 4000000000\nc = \"tent\"\nd = 70000\n";
    static const char other_int[] = "a = 1.5\nb = 4000000000\nc = \"text\"\nd = 70001\n";
    TB_TEST_EXPECT(
        tb_rf_same_program(literals, sizeof(literals) - 1, literals, sizeof(literals) - 1));
    TB_TEST_EXPECT(
        !tb_rf_same_program(literals, sizeof(literals) - 1, other_float, sizeof(other_float) - 1));
    TB_TEST_EXPECT(
        !tb_rf_same_program(literals, sizeof(literals) - 1, other_big, sizeof(other_big) - 1));
    TB_TEST_EXPECT(!tb_rf_same_program(literals, sizeof(literals) - 1, other_string,
                                       sizeof(other_string) - 1));
    TB_TEST_EXPECT(
        !tb_rf_same_program(literals, sizeof(literals) - 1, other_int, sizeof(other_int) - 1));
    /* Handlers, nested methods and locals. */
    static const char rescued[] =
        "def f(a)\n  begin\n    g(a)\n  rescue E => e\n    h(e)\n  end\nend\n";
    static const char ensured[] = "def f(a)\n  begin\n    g(a)\n  ensure\n    h(e)\n  end\nend\n";
    static const char renamed[] =
        "def f(b)\n  begin\n    g(b)\n  rescue E => e\n    h(e)\n  end\nend\n";
    TB_TEST_EXPECT(!tb_rf_same_program(rescued, sizeof(rescued) - 1, ensured, sizeof(ensured) - 1));
    TB_TEST_EXPECT(!tb_rf_same_program(rescued, sizeof(rescued) - 1, renamed, sizeof(renamed) - 1));
}

/* ---------------------------------------------------------------------------
 * Sources the formatter leaves as they are.
 * ------------------------------------------------------------------------- */

TB_TEST(ruby_format, a_syntax_error_names_its_file_and_line_and_changes_nothing)
{
    static const char source[] = "def broken\n  x = (1 +\nend\n";
    tb_ruby_format_output *output = NULL;
    TB_TEST_EXPECT_INT(tb_ruby_format_source("lib/broken.rb", source, sizeof(source) - 1, &output),
                       ==, TB_RUBY_FORMAT_SYNTAX_ERROR);
    TB_TEST_REQUIRE_POINTER(output, !=, NULL);
    TB_TEST_EXPECT_STRING(format_text(output), ==, source);
    TB_TEST_EXPECT(!tb_ruby_format_changed(output));
    TB_TEST_REQUIRE_UINT(tb_ruby_format_diagnostic_count(output), ==, 1);
    const tb_ruby_format_diagnostic *diagnostic = tb_ruby_format_diagnostic_at(output, 0);
    TB_TEST_EXPECT_STRING(diagnostic->file, ==, "lib/broken.rb");
    TB_TEST_EXPECT_STRING(diagnostic->rule, ==, "syntax-error");
    TB_TEST_EXPECT_UINT(diagnostic->line, ==, 3);
    TB_TEST_EXPECT(tb_str_length(diagnostic->message) > 0);
    tb_ruby_format_destroy(output);
}

TB_TEST(ruby_format, malformed_sources_are_refused)
{
    static const char *const sources[] = {
        "class", "x = \"unterminated\n", "foo(1, 2\n", "<<~EOS\nno end\n", "=begin\nnever ended\n",
        "end\n", "def f(a, a)\nend\n",   "x = 1 +\n",  "%w[a b\n",
    };
    for (size_t index = 0; index < TB_TEST_COUNT_OF(sources); index++)
    {
        tb_ruby_format_output *output = NULL;
        size_t length = tb_str_length(sources[index]);
        TB_TEST_EXPECT_INT(tb_ruby_format_source(NULL, sources[index], length, &output), ==,
                           TB_RUBY_FORMAT_SYNTAX_ERROR);
        TB_TEST_EXPECT_STRING(format_text(output), ==, sources[index]);
        TB_TEST_REQUIRE_UINT(tb_ruby_format_diagnostic_count(output), >=, 1);
        TB_TEST_EXPECT_STRING(tb_ruby_format_diagnostic_at(output, 0)->file, ==, "");
        tb_ruby_format_destroy(output);
    }
}

TB_TEST(ruby_format, a_source_that_is_not_utf8_is_invalid)
{
    static const char source[] = "x = 1\ny = \"\xff\"\n";
    tb_ruby_format_output *output = NULL;
    TB_TEST_EXPECT_INT(tb_ruby_format_source("bytes.rb", source, sizeof(source) - 1, &output), ==,
                       TB_RUBY_FORMAT_INVALID);
    TB_TEST_EXPECT_STRING(format_text(output), ==, source);
    TB_TEST_REQUIRE_UINT(tb_ruby_format_diagnostic_count(output), ==, 1);
    TB_TEST_EXPECT_UINT(tb_ruby_format_diagnostic_at(output, 0)->line, ==, 2);
    TB_TEST_EXPECT_STRING(tb_ruby_format_diagnostic_at(output, 0)->rule, ==, "encoding");
    tb_ruby_format_destroy(output);
}

TB_TEST(ruby_format, text_the_lexer_stops_at_is_not_lost)
{
    /* The lexer ends the program at a NUL byte; the text after it would be
     * lost, so the source is left as it is. */
    static const char source[] = "x = 1\n\0y = 2\n";
    tb_ruby_format_output *output = NULL;
    TB_TEST_EXPECT_INT(tb_ruby_format_source("nul.rb", source, sizeof(source) - 1, &output), ==,
                       TB_RUBY_FORMAT_UNSAFE);
    size_t length = 0;
    const char *text = tb_ruby_format_text(output, &length);
    TB_TEST_EXPECT_UINT(length, ==, sizeof(source) - 1);
    TB_TEST_EXPECT_BYTES(text, source, sizeof(source) - 1);
    TB_TEST_EXPECT(has_rule(output, "unsafe"));
    tb_ruby_format_destroy(output);
}

TB_TEST(ruby_format, more_lines_than_the_parser_counts_is_too_large)
{
    size_t lines = 70000;
    char *source = tb_malloc(lines);
    memset(source, '\n', lines);
    tb_ruby_format_output *output = NULL;
    TB_TEST_EXPECT_INT(tb_ruby_format_source("long.rb", source, lines, &output), ==,
                       TB_RUBY_FORMAT_TOO_LARGE);
    TB_TEST_EXPECT(!tb_ruby_format_changed(output));
    tb_ruby_format_destroy(output);
    tb_free(source);
}

TB_TEST(ruby_format, results_have_names)
{
    TB_TEST_EXPECT_STRING(tb_ruby_format_result_name(TB_RUBY_FORMAT_OK), ==, "ok");
    TB_TEST_EXPECT_STRING(tb_ruby_format_result_name(TB_RUBY_FORMAT_INVALID), ==,
                          "invalid argument");
    TB_TEST_EXPECT_STRING(tb_ruby_format_result_name(TB_RUBY_FORMAT_SYNTAX_ERROR), ==,
                          "syntax error");
    TB_TEST_EXPECT_STRING(tb_ruby_format_result_name(TB_RUBY_FORMAT_UNSAFE), ==, "unsafe");
    TB_TEST_EXPECT_STRING(tb_ruby_format_result_name(TB_RUBY_FORMAT_NO_MEMORY), ==,
                          "out of memory");
    TB_TEST_EXPECT_STRING(tb_ruby_format_result_name(TB_RUBY_FORMAT_TOO_LARGE), ==, "too large");
    TB_TEST_EXPECT_STRING(tb_ruby_format_result_name((tb_ruby_format_result)99), ==,
                          "unknown result");
    tb_ruby_format_destroy(NULL);
}

/* ---------------------------------------------------------------------------
 * The style rules a layout cannot fix.
 * ------------------------------------------------------------------------- */

typedef struct rule_case
{
    const char *source;
    const char *rule; /* NULL: no rule is broken */
} rule_case;

static const rule_case rule_cases[] = {
    {"property(:speed, :float, default: 12.0)\n", NULL},
    {"scene.spawn(\"enemy\", under: self)\n", NULL},
    {"def update(dt)\n  return dt\nend\n", NULL},
    {"if count == 0\n  x = 1\nelsif target == nil\n  x = 2\nend\n", NULL},
    {"targets.each do |target|\n  p(target)\nend\n", NULL},
    {"\"#{name} has #{@count}\"\n", NULL},
    {"begin\n  x = 1\nrescue LoadError => error\n  p(error)\nend\n", NULL},
    {"x = { speed: 1 }\n", NULL},
    {"raise(RuntimeError, \"jammed\")\n", NULL},
    {"respond_to?(:eval, true)\n", NULL},
    {"while true\n  break\nend\n", NULL},
    {"x = 1 if y\n", "modifier"},
    {"x = 1 while y\n", "modifier"},
    {"value = risky rescue nil\n", "modifier"},
    {"return unless ready\n", "unless"},
    {"unless ready\n  x = 1\nend\n", "unless"},
    {"until done\n  x = 1\nend\n", "until"},
    {"x = 1 until done\n", "until"},
    {"a = b ? c : d\n", "ternary"},
    {"if a and b\n  x = 1\nend\n", "word-operator"},
    {"if not ready\n  x = 1\nend\n", "word-operator"},
    {"puts [1].map { |x| p(x) }\n", "brace-block"},
    {"list.map { _1 * 2 }\n", "numbered-parameter"},
    {"list.each do\n  p(it)\nend\n", "numbered-parameter"},
    {"list.map(&:name)\n", "symbol-block"},
    {"list.each(&method(:p))\n", "symbol-block"},
    {"@cache ||= {}\n", "or-assign"},
    {"@ready &&= false\n", "or-assign"},
    {"target&.damage(1)\n", "safe-navigation"},
    {"a, b = 1, 2\n", "multiple-assignment"},
    {"names = %w[a b]\n", "percent-literal"},
    {"names = %i[a b]\n", "percent-literal"},
    {"text = %(a b)\n", "percent-literal"},
    {"pattern = %r{a}\n", "percent-literal"},
    {"x = (y = 1; y + 1)\n", "semicolon"},
    {"handler = ->(x) do\n  p(x)\nend\n", "stabby-lambda"},
    {"def speed = 5\n", "endless-def"},
    {"def speed() = 5\n", "endless-def"},
    {"def update dt\nend\n", "def-parentheses"},
    {"name = 'Swift'\n", "single-quote"},
    {"x = \"#{ship.name}\"\n", "interpolation"},
    {"begin\n  x = 1\nrescue\n  x = 2\nend\n", "rescue"},
    {"begin\n  x = 1\nrescue => error\n  x = 2\nend\n", "rescue"},
    {"begin\n  x = 1\nrescue LoadError\n  x = 2\nend\n", "rescue"},
    {"target.send(:fire)\n", "metaprogramming"},
    {"define_method(:fire) do\n  x = 1\nend\n", "metaprogramming"},
    {"property :speed, :float\n", "call-parentheses"},
    {"require \"ship\"\n", "call-parentheses"},
    {"raise ArgumentError, \"no\"\n", "call-parentheses"},
    {"ship.fire -1\n", "call-parentheses"},
};

TB_TEST(ruby_format, each_rule_the_layout_cannot_fix_is_reported)
{
    for (size_t index = 0; index < TB_TEST_COUNT_OF(rule_cases); index++)
    {
        const rule_case *check = &rule_cases[index];
        tb_ruby_format_output *output =
            format_ok("rules.rb", check->source, tb_str_length(check->source));
        if (check->rule == NULL)
        {
            if (tb_ruby_format_diagnostic_count(output) != 0)
            {
                const tb_ruby_format_diagnostic *first = tb_ruby_format_diagnostic_at(output, 0);
                TB_TEST_FAIL("%s: %s, expected none", check->source, first->rule);
            }
        }
        else if (!has_rule(output, check->rule))
        {
            TB_TEST_FAIL("%s: expected %s", check->source, check->rule);
        }
        tb_ruby_format_destroy(output);
    }
}

TB_TEST(ruby_format, a_diagnostic_says_where_in_the_formatted_text)
{
    static const char source[] = "x = 1\n\n\n\ny = 2 if x\n";
    tb_ruby_format_output *output = format_ok("where.rb", source, sizeof(source) - 1);
    TB_TEST_REQUIRE_UINT(tb_ruby_format_diagnostic_count(output), ==, 1);
    const tb_ruby_format_diagnostic *diagnostic = tb_ruby_format_diagnostic_at(output, 0);
    TB_TEST_EXPECT_STRING(diagnostic->file, ==, "where.rb");
    TB_TEST_EXPECT_UINT(diagnostic->line, ==, 3);
    TB_TEST_EXPECT_UINT(diagnostic->column, ==, 7);
    TB_TEST_EXPECT_STRING(diagnostic->rule, ==, "modifier");
    tb_ruby_format_destroy(output);
}

TB_TEST(ruby_format, a_file_holds_one_class_named_after_it)
{
    static const char ship[] = "class Ship < Badger::Actor\nend\n";
    static const char ships[] = "class Ship\nend\n\nclass Boss\nend\n";
    static const char nested[] = "module Enemy\n  class Turret\n  end\nend\n";
    static const char engine[] = "module Engine\nend\n";
    static const char yard[] = "class ShipYard\nend\n";

    tb_ruby_format_output *output = format_ok("ship.rb", ship, sizeof(ship) - 1);
    TB_TEST_EXPECT_UINT(tb_ruby_format_diagnostic_count(output), ==, 0);
    tb_ruby_format_destroy(output);

    output = format_ok("ships.rb", ships, sizeof(ships) - 1);
    TB_TEST_EXPECT(has_rule(output, "one-class"));
    tb_ruby_format_destroy(output);

    output = format_ok("game/ship.rb", nested, sizeof(nested) - 1);
    TB_TEST_EXPECT(has_rule(output, "file-name"));
    tb_ruby_format_destroy(output);

    output = format_ok("game\\turret.rb", nested, sizeof(nested) - 1);
    TB_TEST_EXPECT_UINT(tb_ruby_format_diagnostic_count(output), ==, 0);
    tb_ruby_format_destroy(output);

    output = format_ok("engine.rb", engine, sizeof(engine) - 1);
    TB_TEST_EXPECT_UINT(tb_ruby_format_diagnostic_count(output), ==, 0);
    tb_ruby_format_destroy(output);

    output = format_ok("ship_yard.rb", yard, sizeof(yard) - 1);
    TB_TEST_EXPECT_UINT(tb_ruby_format_diagnostic_count(output), ==, 0);
    tb_ruby_format_destroy(output);

    output = format_ok("shipyard.rb", yard, sizeof(yard) - 1);
    TB_TEST_EXPECT(has_rule(output, "file-name"));
    tb_ruby_format_destroy(output);

    output = format_ok(NULL, yard, sizeof(yard) - 1);
    TB_TEST_EXPECT_UINT(tb_ruby_format_diagnostic_count(output), ==, 0);
    tb_ruby_format_destroy(output);
}
