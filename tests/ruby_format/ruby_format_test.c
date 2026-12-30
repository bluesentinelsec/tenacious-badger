/* badger/ruby_format.h: Ruby laid out in one fixed layout. Golden pairs show
 * the layout; the other cases show what the formatter promises around it:
 * comments kept, idempotence, programs unchanged, sources it refuses left as
 * they are, and the style rules it reports. */
#include "badger/test.h"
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
    /* In a loop's condition, do would end the condition. */
    static const char source[] = "while list.any? { |x| x > 0 }\n  step\nend\n";
    tb_ruby_format_output *output = format_ok("loop.rb", source, sizeof(source) - 1);
    TB_TEST_EXPECT_STRING(format_text(output), ==, source);
    TB_TEST_EXPECT(has_rule(output, "brace-block"));
    tb_ruby_format_destroy(output);
}

TB_TEST(ruby_format, a_command_given_parentheses_lets_its_block_be_written_with_do)
{
    /* Without parentheses, do would give the block to puts, not to map;
     * with them, it gives it to map, as the braces do. */
    static const char source[] = "puts [1, 2].map { |x| x * 2 }\n";
    static const char expected[] = "puts([1, 2].map do |x|\n  x * 2\nend)\n";
    tb_ruby_format_output *output = format_ok("puts.rb", source, sizeof(source) - 1);
    TB_TEST_EXPECT_STRING(format_text(output), ==, expected);
    TB_TEST_EXPECT_UINT(tb_ruby_format_diagnostic_count(output), ==, 0);
    TB_TEST_EXPECT(tb_rf_same_program(source, sizeof(source) - 1, expected, sizeof(expected) - 1));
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

/* Two spellings the comparison counts as one program, or tells apart. */
typedef struct program_pair
{
    const char *first;
    const char *second;
} program_pair;

TB_TEST(ruby_format, the_same_program_check_counts_one_meaning_spelled_two_ways_as_one)
{
    /* What the canonical compile (mrb_parser_state's canonical) makes one:
     * the parentheses around a condition and each ! before it, folded into
     * the branch or loop; and an assignment to a variable, or a return, of
     * an if with both branches, moved into the branches. */
    static const program_pair same[] = {
        {"unless c\n  x\nend\n", "if !c\n  x\nend\n"},
        {"unless c\n  x\nelse\n  y\nend\n", "if !(c)\n  x\nelse\n  y\nend\n"},
        {"x unless c.nil?\n", "if !(c.nil?)\n  x\nend\n"},
        {"until c\n  x\nend\n", "while !c\n  x\nend\n"},
        {"x while (c)\n", "while c\n  x\nend\n"},
        {"if !!c\n  x\nend\n", "if c\n  x\nend\n"},
        {"x = a ? b : c\n", "if a\n  x = b\nelse\n  x = c\nend\n"},
        {"@x = a ? b : c ? d : e\n", "if a\n  @x = b\nelsif c\n  @x = d\nelse\n  @x = e\nend\n"},
        {"def f\n  return a ? b : c\nend\n",
         "def f\n  if a\n    return b\n  else\n    return c\n  end\nend\n"},
        /* Spellings the parser itself makes one. */
        {"a and b\n", "a && b\n"},
        {"not a\n", "!a\n"},
        {"x = 'a'\n", "x = \"a\"\n"},
        {"x = { :a => 1 }\n", "x = { a: 1 }\n"},
        {"x = 1\nx += 2\n", "x = 1\nx = x + 2\n"},
        {"begin\n  x\nrescue => e\n  y\nend\n",
         "begin\n  x\nrescue StandardError => e\n  y\nend\n"},
    };
    for (size_t index = 0; index < TB_TEST_COUNT_OF(same); index++)
    {
        const program_pair *pair = &same[index];
        if (!tb_rf_same_program(pair->first, tb_str_length(pair->first), pair->second,
                                tb_str_length(pair->second)))
        {
            TB_TEST_FAIL("expected one program:\n%s\n%s", pair->first, pair->second);
        }
    }
    /* What it still tells apart: the folding is not a looser comparison. */
    static const program_pair different[] = {
        {"if c\n  x\nend\n", "if !c\n  x\nend\n"},
        {"x = a ? b : c\n", "if a\n  x = c\nelse\n  x = b\nend\n"},
        {"x = a ? b : c\n", "if a\n  y = b\nelse\n  x = c\nend\n"},
        /* An attribute's assignment calls a method: it is not moved. */
        {"a.b = c ? d : e\n", "if c\n  a.b = d\nelse\n  a.b = e\nend\n"},
        {"x = (a if c)\n", "if c\n  x = a\nend\n"},
        {"while c\n  x\nend\n", "until c\n  x\nend\n"},
        {"if c.!(1)\n  x\nend\n", "if !c\n  x\nend\n"},
    };
    for (size_t index = 0; index < TB_TEST_COUNT_OF(different); index++)
    {
        const program_pair *pair = &different[index];
        if (tb_rf_same_program(pair->first, tb_str_length(pair->first), pair->second,
                               tb_str_length(pair->second)))
        {
            TB_TEST_FAIL("expected two programs:\n%s\n%s", pair->first, pair->second);
        }
    }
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
    char *source = (char *)tb_malloc(lines);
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
    /* What the rewrites fix leaves no diagnostic. */
    {"x = 1 if y\n", NULL},
    {"unless ready\n  x = 1\nend\n", NULL},
    {"a = b ? c : d\n", NULL},
    {"if a and b\n  x = 1\nend\n", NULL},
    {"begin\n  x = 1\nrescue => error\n  x = 2\nend\n", NULL},
    /* What they cannot is reported: a rescue modifier rescues what the
     * statement raises, a begin ... end while runs its body first, and in
     * a program that reads its own lines, a rewrite that moves a line is
     * not made. */
    {"value = risky rescue nil\n", "modifier"},
    {"begin\n  x = 1\nend while y\n", "modifier"},
    {"return unless ready\nline = __LINE__\n", "unless"},
    {"return unless ready\nline = __LINE__\n", "modifier"},
    {"begin\n  x = 1\nend until done\n", "until"},
    {"p(a ? b : c)\n", "ternary"},
    {"while list.any? { |x| p(x) }\n  x = 1\nend\n", "brace-block"},
    {"list.map { _1 * 2 }\n", "numbered-parameter"},
    {"list.each do\n  p(it)\nend\n", "numbered-parameter"},
    {"list.map(&:name)\n", "symbol-block"},
    {"list.each(&method(:p))\n", "symbol-block"},
    {"@cache ||= {}\n", "or-assign"},
    {"@ready &&= false\n", "or-assign"},
    {"target&.damage(1)\n", "safe-navigation"},
    {"a, b = 1, 2\n", "multiple-assignment"},
    {"names = %i[a b]\n", "percent-literal"},
    {"names = %W[#{a} b]\n", "percent-literal"},
    {"pattern = %r{a}\n", "percent-literal"},
    {"x = (y = 1; y + 1)\n", "semicolon"},
    {"handler = ->(x) do\n  p(x)\nend\n", "stabby-lambda"},
    {"def speed = 5\n", "endless-def"},
    {"name = \"#{'Swift'}\"\n", "single-quote"},
    {"x = \"#{ship.name}\"\n", "interpolation"},
    /* A variable interpolated without braces is written with them. */
    {"x = \"#@name\"\n", "interpolation"},
    {"x = \"a #$name b\"\n", "interpolation"},
    {"x = \"#@@count\"\n", "interpolation"},
    {"x = <<~EOS\n  #@name\nEOS\n", "interpolation"},
    {"x = \"#@ and #$ alone\"\n", NULL},
    {"begin\n  x = 1\nrescue\n  x = 2\nend\n", "rescue"},
    {"begin\n  x = 1\nrescue LoadError\n  x = 2\nend\n", "rescue"},
    {"target.send(:fire)\n", "metaprogramming"},
    {"define_method(:fire) do\n  x = 1\nend\n", "metaprogramming"},
    {"x = \"#{format \"%d\", 1}\"\n", "call-parentheses"},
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

/* ---------------------------------------------------------------------------
 * The rewrites: one spelling of each thing, written in place of the others.
 * ------------------------------------------------------------------------- */

typedef struct rewrite_case
{
    const char *source;
    const char *expected;
} rewrite_case;

static const rewrite_case rewrite_cases[] = {
    /* Strings: double quotes, and no escape that does nothing. */
    {"name = 'Swift'\n", "name = \"Swift\"\n"},
    {"x = 'a\\'b \"c\" #{d}'\n", "x = \"a'b \\\"c\\\" \\#{d}\"\n"},
    {"x = 'back\\\\slash \\n'\n", "x = \"back\\\\slash \\\\n\"\n"},
    {"x = %q(a (b) \\) c)\n", "x = \"a (b) ) c\"\n"},
    {"x = %Q(a \"b\" #{c})\n", "x = \"a \\\"b\\\" #{c}\"\n"},
    {"x = %Q(a #@b \"c\" #$d.)\n", "x = \"a #@b \\\"c\\\" #$d.\"\n"},
    {"x = '#@b #$c'\n", "x = \"\\#@b \\#$c\"\n"},
    {"x = \"#\\@b #\\$c #\\{d} \\@e\"\n", "x = \"#\\@b #\\$c #\\{d} @e\"\n"},
    {"x = %(a)\n", "x = \"a\"\n"},
    {"x = \"a\\(b\\-c\\x4F\\u00E9\"\n", "x = \"a(b-c\\x4f\\u00e9\"\n"},
    {"x = \"keep \\\" \\\\ \\#{x} \\n\"\n", "x = \"keep \\\" \\\\ \\#{x} \\n\"\n"},
    {"x = \"\\#x #{y}\\'\"\n", "x = \"#x #{y}'\"\n"},
    {"x = ?a\n", "x = \"a\"\n"},
    {"x = :\"name\"\n", "x = :name\n"},
    {"x = :\"two words\"\n", "x = :\"two words\"\n"},
    /* Word lists, numbers and hashes. */
    {"x = %w[a b\\ c]\n", "x = [\"a\", \"b c\"]\n"},
    {"x = %w[\n  a\n  b\n]\n", "x = [\n  \"a\",\n  \"b\"\n]\n"},
    {"x = %w[]\n", "x = []\n"},
    {"x = [0X1F, 017, 1E3, 0d10]\n", "x = [0x1f, 0o17, 1e3, 10]\n"},
    {"x = { :a => 1, \"b\" => 2 }\n", "x = { a: 1, \"b\" => 2 }\n"},
    {"f(:key => 1)\n", "f(key: 1)\n"},
    {"x = [1, 2,]\ny = { a: 1, }\nf(1,)\n", "x = [1, 2]\ny = { a: 1 }\nf(1)\n"},
    /* Calls: parentheses around arguments and parameters, none around nothing. */
    {"puts \"a\"\n", "puts(\"a\")\n"},
    {"raise ArgumentError, \"no\"\n", "raise(ArgumentError, \"no\")\n"},
    {"ship.fire -1\n", "ship.fire(-1)\n"},
    {"puts format \"%d\", 1\n", "puts(format(\"%d\", 1))\n"},
    {"foo x do |y|\n  y\nend\n", "foo(x) do |y|\n  y\nend\n"},
    {"def update dt, other\nend\n", "def update(dt, other)\nend\n"},
    {"def ready()\n  x\nend\n", "def ready\n  x\nend\n"},
    {"x = a.b()\n", "x = a.b\n"},
    {"x = Foo::bar\n", "x = Foo.bar\n"},
    {"handler.(1)\n", "handler.call(1)\n"},
    {"def run(x)\n  super x\nend\n", "def run(x)\n  super(x)\nend\n"},
    {"def call(*args) = [:call, *args]\n", "def call(*args)\n  [:call, *args]\nend\n"},
    {"begin\n  x\nrescue => error\n  y\nend\n",
     "begin\n  x\nrescue StandardError => error\n  y\nend\n"},
    /* Operators. */
    {"x = 1\nx += 2\n", "x = 1\nx = x + 2\n"},
    {"@count -= a + b\n", "@count = @count - (a + b)\n"},
    {"x = 1\nx *= y.size\n", "x = 1\nx = x * y.size\n"},
    {"if not ready\n  x\nend\n", "if !ready\n  x\nend\n"},
    {"a and b or c\n", "a && b || c\n"},
    {"a or b and c\n", "(a || b) && c\n"},
    {"x = y or raise \"missing\"\n", "(x = y) || raise(\"missing\")\n"},
    /* Conditionals: if and while, on lines of their own. */
    {"a = b ? c : d\n", "if b\n  a = c\nelse\n  a = d\nend\n"},
    {"ready ? go : wait\n", "if ready\n  go\nelse\n  wait\nend\n"},
    {"def size(x)\n  return x > 0 ? x : -x\nend\n",
     "def size(x)\n  if x > 0\n    return x\n  else\n    return -x\n  end\nend\n"},
    {"x = a ? 1 : b ? 2 : 3\n", "if a\n  x = 1\nelsif b\n  x = 2\nelse\n  x = 3\nend\n"},
    {"x = 1 if y\n", "if y\n  x = 1\nend\n"},
    {"return unless ready\n", "if !ready\n  return\nend\n"},
    {"step while running\n", "while running\n  step\nend\n"},
    {"x = 1 if a if b\n", "if b\n  if a\n    x = 1\n  end\nend\n"},
    {"foo x if y\n", "if y\n  foo(x)\nend\n"},
    {"x = 1 if y # why\n", "if y\n  x = 1\nend # why\n"},
    {"if (ready)\n  x\nend\n", "if ready\n  x\nend\n"},
    {"while (line = gets)\n  p(line)\nend\n", "while (line = gets)\n  p(line)\nend\n"},
    {"unless a == b\n  x\nend\n", "if !(a == b)\n  x\nend\n"},
    {"unless !done\n  x\nend\n", "if done\n  x\nend\n"},
    {"until done\n  step\nend\n", "while !done\n  step\nend\n"},
    /* A program that reads its lines: what keeps them is still rewritten. */
    {"puts 'a' if y\nline = __LINE__\n", "puts(\"a\") if y\nline = __LINE__\n"},
};

TB_TEST(ruby_format, each_spelling_is_rewritten_to_the_one_the_style_writes)
{
    for (size_t index = 0; index < TB_TEST_COUNT_OF(rewrite_cases); index++)
    {
        const rewrite_case *check = &rewrite_cases[index];
        size_t source_length = tb_str_length(check->source);
        size_t expected_length = tb_str_length(check->expected);
        tb_ruby_format_output *output = format_ok("rewrites.rb", check->source, source_length);
        if (!tb_str_equal(format_text(output), check->expected))
        {
            TB_TEST_FAIL("%s: formatted as\n%s\nexpected\n%s", check->source, format_text(output),
                         check->expected);
        }
        TB_TEST_EXPECT(
            tb_rf_same_program(check->source, source_length, check->expected, expected_length));
        tb_ruby_format_destroy(output);
        output = format_ok("rewrites.rb", check->expected, expected_length);
        if (tb_ruby_format_changed(output))
        {
            TB_TEST_FAIL("%s: formatting it again gives\n%s", check->expected, format_text(output));
        }
        tb_ruby_format_destroy(output);
    }
}

TB_TEST(ruby_format, a_rewrite_keeps_the_comments_it_moves)
{
    static const char source[] = "x = a ? # the condition\n  b : c\n"
                                 "step if ready && # the first\n  set # the second\n";
    tb_ruby_format_output *output = format_ok("comments.rb", source, sizeof(source) - 1);
    const char *text = format_text(output);
    TB_TEST_EXPECT(tb_str_find(text, 0, TB_STR_END, "# the condition") != TB_STR_NOT_FOUND);
    TB_TEST_EXPECT(tb_str_find(text, 0, TB_STR_END, "# the first") != TB_STR_NOT_FOUND);
    TB_TEST_EXPECT(tb_str_find(text, 0, TB_STR_END, "# the second") != TB_STR_NOT_FOUND);
    TB_TEST_EXPECT(tb_rf_same_program(source, sizeof(source) - 1, text, tb_str_length(text)));
    tb_ruby_format_destroy(output);
}

TB_TEST(ruby_format, a_statement_that_starts_a_here_document_is_not_moved)
{
    /* The body follows the line that starts it: an if around the statement
     * would put end inside the body. */
    static const char source[] = "puts(<<~TEXT) if verbose\n  hello\nTEXT\n";
    tb_ruby_format_output *output = format_ok("heredoc.rb", source, sizeof(source) - 1);
    TB_TEST_EXPECT_STRING(format_text(output), ==, source);
    TB_TEST_EXPECT(has_rule(output, "modifier"));
    tb_ruby_format_destroy(output);
}

TB_TEST(ruby_format, a_diagnostic_says_where_in_the_formatted_text)
{
    static const char source[] = "x = 1\n\n\n\ny = risky rescue nil\n";
    tb_ruby_format_output *output = format_ok("where.rb", source, sizeof(source) - 1);
    TB_TEST_REQUIRE_UINT(tb_ruby_format_diagnostic_count(output), ==, 1);
    const tb_ruby_format_diagnostic *diagnostic = tb_ruby_format_diagnostic_at(output, 0);
    TB_TEST_EXPECT_STRING(diagnostic->file, ==, "where.rb");
    TB_TEST_EXPECT_UINT(diagnostic->line, ==, 3);
    TB_TEST_EXPECT_UINT(diagnostic->column, ==, 11);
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
