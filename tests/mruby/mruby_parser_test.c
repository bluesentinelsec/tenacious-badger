/* The engine's tests of mruby's parser (compiler/y.tab.c, generated from
 * compiler/parse.y) and of its memory pool (core/mempool.c), through the C
 * API: what Ruby cannot check without eval. Syntax errors and warnings are
 * captured with mrb_ccontext's capture_errors and checked by message and
 * line; sources that need classes the engine leaves out (Regexp, Rational,
 * Complex) are parsed and compiled without running; and the compiler
 * context's options (kept local variables, line numbers, target classes,
 * enclosing procs, several files read through the partial hook) and the
 * parser's handling of exhausted memory are run as an embedder uses them. */
#include "badger/test.h"

#include "badger/memory.h"
#include "badger/str.h"

#include <mruby.h>
#include <mruby/compile.h>
#include <mruby/proc.h>
#include <mruby/string.h>
#include <mruby/variable.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* A token longer than this is truncated (MRB_PARSER_TOKBUF_MAX). */
#define TB_PARSER_LONGER_THAN_A_TOKEN 70000
/* A heredoc terminator too long to quote in the parser's error message. */
#define TB_PARSER_LONG_TERMINATOR 300
/* Allocation failures tried before the parser is expected to succeed. */
#define TB_PARSER_MAX_FAILURES 400
/* Allocations mrb_parser_new() makes: its pool, and the pool's first page. */
#define TB_PARSER_OWN_ALLOCATIONS 2
/* Lines of a source long enough to fill several of the parser's pool pages. */
#define TB_PARSER_POOL_PAGES_OF_LINES 400

static mrb_state *tb_parser_open(void)
{
    mrb_state *mrb = mrb_open_core(mrb_default_allocf, NULL);
    TB_TEST_REQUIRE(mrb != NULL);
    return mrb;
}

static bool tb_parser_contains(const char *text, const char *part)
{
    return text != NULL && tb_str_find(text, 0, TB_STR_END, part) != TB_STR_NOT_FOUND;
}

/* Parses with errors and warnings captured; the caller frees the parser. */
static struct mrb_parser_state *tb_parser_parse(mrb_state *mrb, const char *source, size_t length)
{
    mrb_ccontext *context = mrb_ccontext_new(mrb);
    context->capture_errors = TRUE;
    struct mrb_parser_state *parser = mrb_parse_nstring(mrb, source, length, context);
    mrb_ccontext_free(mrb, context);
    TB_TEST_REQUIRE(parser != NULL);
    return parser;
}

/* A source with a syntax error, the part of the first message that names
 * it, and the line the parser reports it on. */
typedef struct tb_parser_error_case
{
    const char *source;
    const char *message;
    int line;
} tb_parser_error_case;

static void tb_parser_expect_errors(const tb_parser_error_case *cases, size_t count)
{
    mrb_state *mrb = tb_parser_open();
    for (size_t index = 0; index < count; index++)
    {
        const tb_parser_error_case *error = &cases[index];
        struct mrb_parser_state *parser =
            tb_parser_parse(mrb, error->source, tb_str_length(error->source));
        const char *reported = parser->nerr > 0 ? parser->error_buffer[0].message : "(none)";
        TB_TEST_CONTEXT("source: %s\nreported: %s, line %d", error->source, reported,
                        parser->nerr > 0 ? (int)parser->error_buffer[0].lineno : 0);
        TB_TEST_EXPECT_UINT(parser->nerr, >, 0);
        TB_TEST_EXPECT(parser->tree == NULL);
        if (parser->nerr > 0)
        {
            TB_TEST_EXPECT(tb_parser_contains(reported, error->message));
            TB_TEST_EXPECT_INT(parser->error_buffer[0].lineno, ==, error->line);
        }
        mrb_parser_free(parser);
    }
    mrb_close(mrb);
}

/* Rules of the grammar that reject what they parse. */
TB_TEST(mruby_parser, grammar_rules_report_what_ruby_rejects)
{
    static const tb_parser_error_case cases[] = {
        {"BEGIN { 1 }", "BEGIN not supported", 1},
        {"END { 1 }", "END not supported", 1},
        {"A::B += 1", "constant re-assignment", 1},
        {"::A += 1", "constant re-assignment", 1},
        {"A::B += foo 1", "constant re-assignment", 1},
        {"$1 = 1", "can't set variable $1", 1},
        {"$& = 1", "can't set variable $&", 1},
        {"$1 += 1", "can't set variable $1", 1},
        {"$` += foo 1", "can't set variable $`", 1},
        {"$1, a = 1, 2", "can't set variable $1", 1},
        {"proc { _1 = 1 }", "can't assign to numbered parameter", 1},
        {"proc { _1 += 1 }", "can't assign to numbered parameter", 1},
        {"class foo; end", "class/module name must be CONSTANT", 1},
        {"def m\n  class C; end\nend", "class definition in method body", 2},
        {"def m\n  module M; end\nend", "module definition in method body", 2},
        {"def m\n  C = 1\nend", "dynamic constant assignment", 2},
        {"def m\n  A::C = 1\nend", "dynamic constant assignment", 2},
        {"def m\n  ::C = 1\nend", "dynamic constant assignment", 2},
        {"def m\n  A::C, b = 1, 2\nend", "dynamic constant assignment", 2},
        {"def m\n  ::C, b = 1, 2\nend", "dynamic constant assignment", 2},
        {"def f(C); end", "formal argument cannot be a constant", 1},
        {"def f(@a); end", "formal argument cannot be an instance variable", 1},
        {"def f($a); end", "formal argument cannot be a global variable", 1},
        {"def f(@@a); end", "formal argument cannot be a class variable", 1},
        {"proc { |_1| }", "formal argument cannot be a numbered parameter", 1},
        {"proc { ->(_1) { } }", "formal argument cannot be a numbered parameter", 1},
        {"def f(a, a); end", "duplicated argument name", 1},
        {"proc { |x| _1 }", "ordinary parameter is defined", 1},
        {"proc { _1; proc { _1 } }", "numbered parameter used in outer block", 1},
        {"proc { proc { _1 }; _1 }", "numbered parameter used in inner block", 1},
        {"def x=(v) = v", "setter method cannot be defined by endless method definition", 1},
        {"def (1).foo; end", "can't define singleton method for literals", 1},
        {"def (\"s#{1}\").foo; end", "can't define singleton method for literals", 1},
        {"def ([1]).foo; end", "can't define singleton method for literals", 1},
        {"def (1.5).foo; end", "can't define singleton method for literals", 1},
        {"foo(&b) { }", "both block arg and actual block given", 1},
        {"foo 1, &b do end", "both block arg and actual block given", 1},
        {"super(&b) { }", "both block arg and actual block given", 1},
        {"o.m(&b) { }", "both block arg and actual block given", 1},
        {"def m; yield(&b); end", "both block arg and actual block given", 1},
        {"def m; yield 1 do end; end", "block given to yield", 1},
        {"return 1, &b", "block argument should not be given", 1},
        {"proc { next 1, &b }", "block argument should not be given", 1},
        {"def m; (return) + 1; end", "void value expression", 1},
        {"def m; x = (return) rescue 1; end", "void value expression", 1},
        {"def m; (1 && (return)) + 1; end", "void value expression", 1},
        {"def m = (return)", "void value expression", 1},
        {"proc { (next) + 1 }", "void value expression", 1},
        {"proc { (redo) + 1 }", "void value expression", 1},
        {"proc { (break) + 1 }", "void value expression", 1},
        {"begin; rescue; (retry) + 1; end", "void value expression", 1},
        {"def f; g(...); end", "unexpected argument forwarding ...", 1},
    };
    tb_parser_expect_errors(cases, TB_TEST_COUNT_OF(cases));
}

/* What the lexer refuses to read as a token. */
TB_TEST(mruby_parser, the_lexer_reports_malformed_tokens)
{
    static const tb_parser_error_case cases[] = {
        {"x = ?", "incomplete character syntax", 1},
        {"x = ? ", "invalid character syntax; use ?\\s", 1},
        {"x = ?\n", "invalid character syntax; use ?\\n", 1},
        {"x = ?\t", "invalid character syntax; use ?\\t", 1},
        {"x = ?\v", "invalid character syntax; use ?\\v", 1},
        {"x = ?\r", "invalid character syntax; use ?\\r", 1},
        {"x = ?\f", "invalid character syntax; use ?\\f", 1},
        {"x = .5", "no .<digit> floating literal anymore; put 0 before dot", 1},
        {"x = 0x", "numeric literal without digits", 1},
        {"x = 0b", "numeric literal without digits", 1},
        {"x = 0d", "numeric literal without digits", 1},
        {"x = 0o", "numeric literal without digits", 1},
        {"x = 0o_1", "numeric literal without digits", 1},
        {"x = 0x1__2", "trailing non digit in number: _", 1},
        {"x = 0x1_", "trailing non digit in number: _", 1},
        {"x = 0b1__0", "trailing non digit in number: _", 1},
        {"x = 0b1_", "trailing non digit in number: _", 1},
        {"x = 0d1__0", "trailing non digit in number: _", 1},
        {"x = 0d1_", "trailing non digit in number: _", 1},
        {"x = 0_", "trailing non digit in number: _", 1},
        {"x = 0_1_", "trailing non digit in number: _", 1},
        {"x = 0_1__2", "trailing non digit in number: _", 1},
        {"x = 08", "Invalid octal digit", 1},
        {"x = 078", "Invalid octal digit", 1},
        {"x = 1_.5", "trailing non digit in number: _", 1},
        {"x = 1__2", "trailing non digit in number: _", 1},
        {"x = 1_", "trailing non digit in number: _", 1},
        {"x = 1e_", "trailing non digit in number: e", 1},
        {"x = 1_e5", "trailing non digit in number: _", 1},
        {"x = 1e+", "trailing non digit in number: +", 1},
        {"x = \"\\x\"", "invalid hex escape", 1},
        {"x = \"\\u{110000}\"", "invalid Unicode code point", 1},
        {"x = \"\\u{41\"", "invalid Unicode code point", 1},
        {"x = ?\\u{41", "invalid escape character syntax", 1},
        {"x = ?\\u{110000}", "invalid Unicode code point", 1},
        {"x = \"\\Mx\"", "Invalid escape character syntax", 1},
        {"x = \"\\Cx\"", "Invalid escape character syntax", 1},
        {"x = \"\\M-", "Invalid escape character syntax", 1},
        {"x = \"\\c", "Invalid escape character syntax", 1},
        {"x = \"\\", "Invalid escape character syntax", 1},
        {"x = ?\\M-", "Invalid escape character syntax", 1},
        {"x = ?\\x", "Invalid escape character syntax", 1},
        {"x = \"abc", "unterminated string meets end of file", 1},
        {"x = 'abc", "unterminated string meets end of file", 1},
        {"x = <<EOS\nabc\n", "can't find heredoc delimiter \"EOS\" anywhere before EOF", 4},
        {"x = <<-EOS\n  abc\n  EO", "can't find heredoc delimiter \"EOS\" anywhere before EOF", 4},
        {"x = <<\"EOS\nabc\nEOS\n", "unterminated here document identifier", 1},
        {"x = <<'EOS", "unterminated here document identifier", 1},
        {"=begin\nnever ends\n", "embedded document meets end of file", 3},
        {"x = %za", "unknown type of %string", 1},
        {"x = %z(a)", "unknown type of %string", 1},
        {"x = %", "unterminated quoted string meets end of file", 1},
        {"x = %q", "unterminated quoted string meets end of file", 1},
        {"x = %(abc", "unterminated string meets end of file", 1},
        {"x = $", "incomplete global variable syntax", 1},
        {"x = @", "incomplete instance variable syntax", 1},
        {"x = @@", "incomplete class variable syntax", 1},
        {"x = @1", "wrong instance variable name: @1", 1},
        {"x = @@1", "wrong class variable name: @@1", 1},
        {"x = 1\nx = \x01", "Invalid char in expression: 0x01", 2},
        {"x = /a/z", "unknown regexp option - z", 1},
        {"x = /a/zq", "unknown regexp options - zq", 1},
        {"x = 1e2r", "syntax error", 1},
    };
    tb_parser_expect_errors(cases, TB_TEST_COUNT_OF(cases));
}

/* A \u escape without braces takes exactly four hex digits, as Ruby's does:
 * fewer is an error, not the code point the digits spell. */
TB_TEST(mruby_parser, a_bare_unicode_escape_needs_four_hex_digits)
{
    static const tb_parser_error_case cases[] = {
        {"x = \"\\u12\"", "invalid Unicode escape", 1},
        {"x = \"\\u123\"", "invalid Unicode escape", 1},
        {"x = \"\\u1\"", "invalid Unicode escape", 1},
        {"x = '' \"\\u004\"", "invalid Unicode escape", 1},
    };
    tb_parser_expect_errors(cases, TB_TEST_COUNT_OF(cases));

    mrb_state *mrb = tb_parser_open();
    mrb_value result = mrb_load_string(mrb, "\"\\u0041\\u00e9z\"");
    TB_TEST_REQUIRE(mrb->exc == NULL);
    TB_TEST_REQUIRE(mrb_string_p(result));
    TB_TEST_EXPECT_STRING(mrb_str_to_cstr(mrb, result), ==, "A\xc3\xa9z");
    mrb_close(mrb);
}

/* $- and one letter is one global variable's name ($-w, $-v), as in Ruby. */
TB_TEST(mruby_parser, a_dash_global_takes_its_letter)
{
    mrb_state *mrb = tb_parser_open();
    mrb_value result = mrb_load_string(mrb, "$-w = 5\n$-w + 1");
    TB_TEST_REQUIRE(mrb->exc == NULL);
    TB_TEST_EXPECT(mrb_integer_p(result) && mrb_integer(result) == 6);
    result = mrb_load_string(mrb, "$-v = 2\n$-w * $-v");
    TB_TEST_REQUIRE(mrb->exc == NULL);
    TB_TEST_EXPECT(mrb_integer_p(result) && mrb_integer(result) == 10);
    mrb_close(mrb);
}

/* Ordinary syntax errors, which Bison describes by the token it met and the
 * tokens it expected, and their lines. */
TB_TEST(mruby_parser, syntax_errors_name_the_unexpected_token)
{
    static const tb_parser_error_case cases[] = {
        {"1 +", "syntax error, unexpected end of file", 1},
        {"def", "syntax error, unexpected end of file", 1},
        {")", "syntax error, unexpected ')'", 1},
        {"x = [1, 2", "syntax error, unexpected end of file", 1},
        {"x = 1\ny = 2\nz = (3", "syntax error, unexpected end of file", 3},
        {"foo(1,", "syntax error", 1},
        {"if true then", "syntax error, unexpected end of file", 1},
        {"class", "syntax error, unexpected end of file", 1},
        {"x = 1 2", "syntax error, unexpected integer literal", 1},
        {"x = 'a' 'b' 1", "syntax error, unexpected integer literal", 1},
        {"x = [}", "syntax error, unexpected '}'", 1},
        {"a.b.c(", "syntax error, unexpected end of file", 1},
        {"case", "syntax error, unexpected end of file", 1},
        {"x = $ ", "syntax error", 1},
        {"x = @ ", "syntax error", 1},
        {"x = \\y", "syntax error, unexpected invalid token", 1},
        {"x = 1 \r y = 2", "syntax error, unexpected local variable or method", 1},
        {"while", "syntax error, unexpected end of file", 1},
        {"for x in", "syntax error, unexpected end of file", 1},
        {"x = 1 if", "syntax error, unexpected end of file", 1},
        {"def foo(a, b", "syntax error", 1},
        {"x = :", "syntax error", 1},
        {"x = *", "syntax error", 1},
        {"x = ** 1", "syntax error", 1},
        {"alias", "syntax error, unexpected end of file", 1},
        {"x = 1 then", "syntax error, unexpected \"'then'\", expecting end of file", 1},
        {"rescue", "syntax error, unexpected \"'rescue'\"", 1},
        {"x = end", "syntax error, unexpected \"'end'\"", 1},
        {"1 ? 2", "syntax error, unexpected end of file", 1},
        {"x = a ?? b", "syntax error", 1},
        {"foo <<-1", "can't find heredoc delimiter \"1\" anywhere before EOF", 3},
        {"x = ~", "syntax error", 1},
        {"x = &", "syntax error", 1},
        {"x = 1; y = ; z = 2; w = )", "syntax error", 1},
        {"x = 'a'\ny = ", "syntax error, unexpected end of file", 2},
    };
    tb_parser_expect_errors(cases, TB_TEST_COUNT_OF(cases));
}

/* A syntax error does not stop the parser: it goes on to report the errors
 * after it. */
TB_TEST(mruby_parser, the_parser_recovers_to_report_later_errors)
{
    static const char source[] = "x = )\ny = 1\nz = )\n";
    mrb_state *mrb = tb_parser_open();
    struct mrb_parser_state *parser = tb_parser_parse(mrb, source, sizeof(source) - 1);
    TB_TEST_EXPECT_UINT(parser->nerr, >=, 2);
    if (parser->nerr >= 2)
    {
        TB_TEST_EXPECT_INT(parser->error_buffer[0].lineno, ==, 1);
        TB_TEST_EXPECT_INT(parser->error_buffer[1].lineno, >, 1);
    }
    mrb_parser_free(parser);
    static const char top[] = "BEGIN { }\nx = 1\nBEGIN { }\n";
    parser = tb_parser_parse(mrb, top, sizeof(top) - 1);
    TB_TEST_EXPECT_UINT(parser->nerr, ==, 2);
    mrb_parser_free(parser);
    mrb_close(mrb);
}

/* More errors than the parser keeps messages for are counted all the same. */
TB_TEST(mruby_parser, errors_past_the_message_buffer_are_counted)
{
    static const char source[] = "BEGIN{}\nBEGIN{}\nBEGIN{}\nBEGIN{}\nBEGIN{}\nBEGIN{}\n"
                                 "BEGIN{}\nBEGIN{}\nBEGIN{}\nBEGIN{}\nBEGIN{}\nBEGIN{}\n";
    mrb_state *mrb = tb_parser_open();
    struct mrb_parser_state *parser = tb_parser_parse(mrb, source, sizeof(source) - 1);
    TB_TEST_EXPECT_UINT(parser->nerr, ==, 12);
    TB_TEST_EXPECT_STRING(parser->error_buffer[9].message, ==, "BEGIN not supported");
    mrb_parser_free(parser);
    mrb_close(mrb);
}

/* A string longer than a token may be is cut short, with an error. */
TB_TEST(mruby_parser, a_token_too_long_is_truncated_with_an_error)
{
    mrb_state *mrb = tb_parser_open();
    size_t length = TB_PARSER_LONGER_THAN_A_TOKEN + 6;
    char *source = (char *)tb_malloc(length);
    memcpy(source, "x = \"", 5);
    memset(source + 5, 'a', TB_PARSER_LONGER_THAN_A_TOKEN);
    source[length - 1] = '"';
    struct mrb_parser_state *parser = tb_parser_parse(mrb, source, length);
    TB_TEST_EXPECT_UINT(parser->nerr, >, 0);
    TB_TEST_EXPECT_STRING(parser->error_buffer[0].message, ==, "string too long (truncated)");
    mrb_parser_free(parser);
    tb_free(source);
    mrb_close(mrb);
}

/* A heredoc whose terminator is too long to quote is reported without it. */
TB_TEST(mruby_parser, a_missing_long_heredoc_terminator_is_reported_unquoted)
{
    mrb_state *mrb = tb_parser_open();
    size_t length = 6 + TB_PARSER_LONG_TERMINATOR + 5;
    char *source = (char *)tb_malloc(length);
    memcpy(source, "x = <<", 6);
    memset(source + 6, 'E', TB_PARSER_LONG_TERMINATOR);
    memcpy(source + 6 + TB_PARSER_LONG_TERMINATOR, "\nab\n\n", 5);
    struct mrb_parser_state *parser = tb_parser_parse(mrb, source, length);
    TB_TEST_EXPECT_UINT(parser->nerr, >, 0);
    TB_TEST_EXPECT_STRING(parser->error_buffer[0].message, ==,
                          "can't find heredoc delimiter anywhere before EOF");
    mrb_parser_free(parser);
    tb_free(source);
    mrb_close(mrb);
}

/* A source that parses with a warning, and the part of the warning. */
typedef struct tb_parser_warning_case
{
    const char *source;
    const char *warning;
} tb_parser_warning_case;

TB_TEST(mruby_parser, warnings_are_captured_without_failing_the_parse)
{
    static const tb_parser_warning_case cases[] = {
        {"begin; 1; else; 2; end", "else without rescue is useless"},
        {"foo **h", "'**' interpreted as argument prefix"},
        {"foo *a", "'*' interpreted as argument prefix"},
        {"foo &b", "'&' interpreted as argument prefix"},
        {"foo -1", "ambiguous first argument; put parentheses or even spaces"},
        {"foo +x", "ambiguous first argument; put parentheses or even spaces"},
        {"x = $99999999999999999999", "capture group index too big; always nil"},
    };
    mrb_state *mrb = tb_parser_open();
    for (size_t index = 0; index < TB_TEST_COUNT_OF(cases); index++)
    {
        const tb_parser_warning_case *warning = &cases[index];
        struct mrb_parser_state *parser =
            tb_parser_parse(mrb, warning->source, tb_str_length(warning->source));
        const char *reported = parser->nwarn > 0 ? parser->warn_buffer[0].message : "(none)";
        TB_TEST_CONTEXT("source: %s\nwarned: %s", warning->source, reported);
        TB_TEST_EXPECT_UINT(parser->nerr, ==, 0);
        TB_TEST_EXPECT_UINT(parser->nwarn, >, 0);
        TB_TEST_EXPECT(tb_parser_contains(reported, warning->warning));
        mrb_parser_free(parser);
    }
    mrb_close(mrb);
}

/* Warnings past the message buffer are counted. */
TB_TEST(mruby_parser, warnings_past_the_message_buffer_are_counted)
{
    static const char source[] = "foo *a\nfoo *a\nfoo *a\nfoo *a\nfoo *a\nfoo *a\n"
                                 "foo *a\nfoo *a\nfoo *a\nfoo *a\nfoo *a\nfoo *a\n";
    mrb_state *mrb = tb_parser_open();
    struct mrb_parser_state *parser = tb_parser_parse(mrb, source, sizeof(source) - 1);
    TB_TEST_EXPECT_UINT(parser->nerr, ==, 0);
    TB_TEST_EXPECT_UINT(parser->nwarn, ==, 12);
    mrb_parser_free(parser);
    mrb_close(mrb);
}

/* Sources that the parser and the code generator accept, which name classes
 * the engine leaves out (Regexp, Rational, Complex) or what is never run. */
TB_TEST(mruby_parser, literals_of_classes_the_engine_leaves_out_compile)
{
    static const char *const sources[] = {
        "x = /ab/",
        "x = /a b/xmno",
        "x = /a#{1}b/i",
        "x = %r{a/b}",
        "x = %r(a#{1})m",
        "x = 'a' =~ /a/",
        "x = foo /a/",
        "x = 1r",
        "x = 1i",
        "x = 1ri",
        "x = 1.5r",
        "x = 1.5i",
        "x = 1.5ri",
        "x = 0x10r",
        "x = 0b1i",
        "x = 0d1r",
        "x = 017i",
        "x = $~; y = $1; z = $9",
        "x = {:a==>1}",
        "x = 1\r\ny = 2\r\n",
        "x = 1 # a comment at the end",
        "foo <<-(1)",
        "foo <<~(1)",
        "x = 1 <<-1",
        "x = <<~EOS\n\tone\n\t  two\n\t\tthree\n  EOS\n",
        "x = <<~EOS\n  a\\\n  b\n  EOS\n",
        "x = <<~EOS\n  #{1}\n\n\n  EOS\n",
        "def foo(...) = bar(...)",
        "def foo(*, **, &) = bar(*, **, &)",
        "x = :\"\"",
        "x = {\"#{1}a\": 1}",
        "foo(\n  1,\n  2\n)",
        "x = -> (a, b = 1, *c, d, e:, f: 2, **g, &h) { }",
        "x = ->(a) do a end",
        "x = lambda { |a, (b, c), *d| }",
        "a = *b, c",
        "a, b = *c",
        "a = 1 if b and not c or d",
        "x = [1, 2].each do |a| end.size",
        "foo 1 do end.bar 2 do end",
        "foo.bar 1 do end",
        "o::C::D",
        "x = o::C ? 1 : 2",
        "x = defined?(a) && defined?(@b)",
        "undef a, :b, :\"c\"",
        "alias a b; alias :c :d",
        "x = __LINE__ + __ENCODING__.to_s.size",
    };
    mrb_state *mrb = tb_parser_open();
    for (size_t index = 0; index < TB_TEST_COUNT_OF(sources); index++)
    {
        const char *source = sources[index];
        struct mrb_parser_state *parser = tb_parser_parse(mrb, source, tb_str_length(source));
        TB_TEST_CONTEXT("source: %s\nreported: %s", source,
                        parser->nerr > 0 ? parser->error_buffer[0].message : "(none)");
        TB_TEST_EXPECT_UINT(parser->nerr, ==, 0);
        if (parser->nerr == 0)
        {
            int arena = mrb_gc_arena_save(mrb);
            struct RProc *proc = mrb_generate_code(mrb, parser);
            TB_TEST_EXPECT(proc != NULL);
            mrb_gc_arena_restore(mrb, arena);
        }
        mrb_parser_free(parser);
    }
    mrb_close(mrb);
}

/* The message of the exception a failed load leaves. */
static void tb_parser_expect_exception(mrb_state *mrb, const char *message)
{
    TB_TEST_REQUIRE(mrb->exc != NULL);
    mrb_value text = mrb_funcall(mrb, mrb_obj_value(mrb->exc), "message", 0);
    mrb->exc = NULL;
    TB_TEST_REQUIRE(mrb_string_p(text));
    TB_TEST_EXPECT_STRING(mrb_str_to_cstr(mrb, text), ==, message);
}

/* A load that fails to parse raises SyntaxError, with the first message and
 * its line when errors are captured, and plainly when they are not. */
TB_TEST(mruby_parser, a_load_that_fails_to_parse_raises_syntax_error)
{
    mrb_state *mrb = tb_parser_open();
    mrb_value result = mrb_load_string(mrb, "x = )");
    TB_TEST_EXPECT(mrb_undef_p(result));
    tb_parser_expect_exception(mrb, "syntax error");

    mrb_ccontext *context = mrb_ccontext_new(mrb);
    context->capture_errors = TRUE;
    result = mrb_load_string_cxt(mrb, "x = 1\nBEGIN { }", context);
    TB_TEST_EXPECT(mrb_undef_p(result));
    TB_TEST_EXPECT_UINT(context->parser_nerr, ==, 1);
    tb_parser_expect_exception(mrb, "line 2: BEGIN not supported");
    mrb_ccontext_free(mrb, context);

    TB_TEST_EXPECT(mrb_undef_p(mrb_load_exec(mrb, NULL, NULL)));
    mrb_close(mrb);
}

/* The plain entry points parse and run a source. */
TB_TEST(mruby_parser, the_plain_entry_points_run_a_source)
{
    mrb_state *mrb = tb_parser_open();
    mrb_value result = mrb_load_string(mrb, "1 + 2");
    TB_TEST_EXPECT(mrb_integer_p(result) && mrb_integer(result) == 3);
    result = mrb_load_nstring(mrb, "4 + 5 ignored", 5);
    TB_TEST_EXPECT(mrb_integer_p(result) && mrb_integer(result) == 9);
    struct mrb_parser_state *parser = mrb_parse_string(mrb, "x = 1", NULL);
    TB_TEST_REQUIRE(parser != NULL);
    TB_TEST_EXPECT_UINT(parser->nerr, ==, 0);
    result = mrb_load_exec(mrb, parser, NULL);
    TB_TEST_EXPECT(mrb_integer_p(result) && mrb_integer(result) == 1);
    result = mrb_load_string(mrb, "raise 'boom'");
    TB_TEST_EXPECT(mrb_nil_p(result));
    tb_parser_expect_exception(mrb, "boom");
    mrb_close(mrb);
}

/* A context that runs several loads keeps the local variables of each for
 * the next, as an interactive shell does, until they are cleaned up. */
TB_TEST(mruby_parser, a_context_keeps_local_variables_between_loads)
{
    mrb_state *mrb = tb_parser_open();
    mrb_ccontext *context = mrb_ccontext_new(mrb);
    context->capture_errors = TRUE;
    mrb_value result = mrb_load_string_cxt(mrb, "a = 40; b = 2", context);
    TB_TEST_EXPECT(mrb_integer_p(result) && mrb_integer(result) == 2);
    TB_TEST_EXPECT_INT(context->slen, ==, 2);
    TB_TEST_EXPECT(context->keep_lv);
    result = mrb_load_string_cxt(mrb, "a + b", context);
    TB_TEST_EXPECT(mrb_integer_p(result) && mrb_integer(result) == 42);
    mrb_ccontext_cleanup_local_variables(mrb, context);
    TB_TEST_EXPECT(context->syms == NULL);
    TB_TEST_EXPECT_INT(context->slen, ==, 0);
    TB_TEST_EXPECT(!context->keep_lv);
    result = mrb_load_string_cxt(mrb, "a", context);
    TB_TEST_EXPECT(mrb_nil_p(result));
    tb_parser_expect_exception(mrb, "undefined method 'a' for Object");
    mrb_ccontext_cleanup_local_variables(mrb, context);
    mrb_ccontext_free(mrb, context);
    mrb_close(mrb);
}

/* A context's line number, file name and target class. */
TB_TEST(mruby_parser, a_context_sets_the_line_file_and_target_class)
{
    mrb_state *mrb = tb_parser_open();
    mrb_ccontext *context = mrb_ccontext_new(mrb);
    context->capture_errors = TRUE;
    context->lineno = 10;
    TB_TEST_EXPECT_STRING(mrb_ccontext_filename(mrb, context, "first.rb"), ==, "first.rb");
    TB_TEST_EXPECT_STRING(mrb_ccontext_filename(mrb, context, "second.rb"), ==, "second.rb");
    TB_TEST_EXPECT_STRING(mrb_ccontext_filename(mrb, context, NULL), ==, "second.rb");
    struct mrb_parser_state *parser = mrb_parse_string(mrb, "x = 1\nBEGIN { }", context);
    TB_TEST_REQUIRE(parser != NULL);
    TB_TEST_EXPECT_UINT(parser->nerr, ==, 1);
    TB_TEST_EXPECT_INT(parser->error_buffer[0].lineno, ==, 11);
    TB_TEST_EXPECT_STRING(mrb_sym_name(mrb, mrb_parser_get_filename(parser, 0)), ==, "second.rb");
    TB_TEST_EXPECT_UINT(mrb_parser_get_filename(parser, 1), ==, 0);
    mrb_parser_free(parser);

    struct RClass *target = mrb_define_class(mrb, "ParserTarget", mrb->object_class);
    context->target_class = target;
    context->lineno = 0;
    mrb_value result = mrb_load_string_cxt(mrb, "def parser_targeted = 7", context);
    TB_TEST_EXPECT(mrb->exc == NULL);
    TB_TEST_EXPECT(mrb_symbol_p(result));
    TB_TEST_EXPECT(mrb_obj_respond_to(mrb, target, mrb_intern_lit(mrb, "parser_targeted")));
    mrb_ccontext_free(mrb, context);
    mrb_close(mrb);
}

/* A name that is a local variable of an enclosing proc is read as one: a
 * minus after it subtracts instead of starting an argument. */
TB_TEST(mruby_parser, an_enclosing_proc_supplies_local_variables)
{
    mrb_state *mrb = tb_parser_open();
    mrb_ccontext *context = mrb_ccontext_new(mrb);
    context->no_exec = TRUE;
    mrb_value outer = mrb_load_string_cxt(mrb, "outer = 1; other = 2", context);
    mrb_ccontext_free(mrb, context);
    TB_TEST_REQUIRE(mrb_proc_p(outer));
    mrb_gc_register(mrb, outer);

    context = mrb_ccontext_new(mrb);
    context->capture_errors = TRUE;
    context->upper = mrb_proc_ptr(outer);
    static const char known[] = "outer -1";
    struct mrb_parser_state *parser = mrb_parse_nstring(mrb, known, sizeof(known) - 1, context);
    TB_TEST_REQUIRE(parser != NULL);
    TB_TEST_EXPECT_UINT(parser->nerr, ==, 0);
    TB_TEST_EXPECT_UINT(parser->nwarn, ==, 0);
    mrb_parser_free(parser);
    static const char unknown[] = "missing -1";
    parser = mrb_parse_nstring(mrb, unknown, sizeof(unknown) - 1, context);
    TB_TEST_REQUIRE(parser != NULL);
    TB_TEST_EXPECT_UINT(parser->nwarn, ==, 1);
    mrb_parser_free(parser);
    mrb_ccontext_free(mrb, context);
    mrb_gc_unregister(mrb, outer);
    mrb_close(mrb);
}

/* Each top-level local variable of a parse, in order, until the callback
 * stops the walk. */
typedef struct tb_parser_variables
{
    mrb_sym names[4];
    size_t count;
    size_t stop_after;
} tb_parser_variables;

typedef mrb_bool tb_parser_variable_callback(mrb_state *mrb, mrb_sym sym, void *user);
void mrb_parser_foreach_top_variable(mrb_state *mrb, struct mrb_parser_state *p,
                                     tb_parser_variable_callback *func, void *user);

static mrb_bool tb_parser_collect_variable(mrb_state *mrb, mrb_sym sym, void *user)
{
    (void)mrb;
    tb_parser_variables *variables = (tb_parser_variables *)user;
    TB_TEST_EXPECT_UINT(variables->count, <, TB_TEST_COUNT_OF(variables->names));
    if (variables->count >= TB_TEST_COUNT_OF(variables->names))
    {
        return FALSE;
    }
    variables->names[variables->count] = sym;
    variables->count += 1;
    return variables->count < variables->stop_after;
}

TB_TEST(mruby_parser, the_top_level_variables_of_a_parse_are_walked)
{
    static const char source[] = "a = 1; b = 2; c = 3";
    mrb_state *mrb = tb_parser_open();
    struct mrb_parser_state *parser = tb_parser_parse(mrb, source, sizeof(source) - 1);
    tb_parser_variables all = {.stop_after = 10};
    mrb_parser_foreach_top_variable(mrb, parser, tb_parser_collect_variable, &all);
    TB_TEST_EXPECT_UINT(all.count, ==, 3);
    TB_TEST_EXPECT_STRING(mrb_sym_name(mrb, all.names[0]), ==, "a");
    TB_TEST_EXPECT_STRING(mrb_sym_name(mrb, all.names[2]), ==, "c");
    tb_parser_variables first = {.stop_after = 1};
    mrb_parser_foreach_top_variable(mrb, parser, tb_parser_collect_variable, &first);
    TB_TEST_EXPECT_UINT(first.count, ==, 1);
    mrb_parser_free(parser);
    mrb_close(mrb);
}

/* The files of a program, which the partial hook hands the parser in turn. */
typedef struct tb_parser_files
{
    const char *const *names;
    const char *const *sources;
    size_t count;
    size_t next;
} tb_parser_files;

static int tb_parser_next_file(struct mrb_parser_state *parser)
{
    tb_parser_files *files = (tb_parser_files *)parser->cxt->partial_data;
    if (files->next >= files->count)
    {
        return -1;
    }
    const char *source = files->sources[files->next];
    parser->s = source;
    parser->send = source + tb_str_length(source);
    mrb_parser_set_filename(parser, files->names[files->next]);
    files->next += 1;
    return 0;
}

/* Several files compile as one program, each under its own name: the third
 * returns to the first file's name. */
TB_TEST(mruby_parser, the_partial_hook_reads_several_files_as_one_program)
{
    static const char *const names[] = {"one.rb", "two.rb", "one.rb"};
    static const char *const sources[] = {"a = 1\n", "b = a + 1\n", "a + b"};
    tb_parser_files files = {names, sources, TB_TEST_COUNT_OF(names), 1};
    mrb_state *mrb = tb_parser_open();
    mrb_ccontext *context = mrb_ccontext_new(mrb);
    context->capture_errors = TRUE;
    mrb_ccontext_filename(mrb, context, names[0]);
    mrb_ccontext_partial_hook(mrb, context, tb_parser_next_file, &files);
    TB_TEST_EXPECT(context->partial_data == &files);
    mrb_value result = mrb_load_string_cxt(mrb, sources[0], context);
    TB_TEST_EXPECT(mrb->exc == NULL);
    TB_TEST_EXPECT(mrb_integer_p(result) && mrb_integer(result) == 3);
    TB_TEST_EXPECT_UINT(files.next, ==, 3);
    mrb_ccontext_free(mrb, context);
    mrb_close(mrb);
}

/* An allocator that fails once a number of allocations have succeeded. */
typedef struct tb_parser_failing
{
    size_t remaining;
    size_t failures;
} tb_parser_failing;

static void *tb_parser_failing_allocf(mrb_state *mrb, void *pointer, size_t size, void *user)
{
    tb_parser_failing *failing = (tb_parser_failing *)user;
    if (size != 0)
    {
        if (failing->remaining == 0)
        {
            failing->failures += 1;
            return NULL;
        }
        failing->remaining -= 1;
    }
    return mrb_default_allocf(mrb, pointer, size, NULL);
}

static void tb_parser_fail_after(mrb_state *mrb, tb_parser_failing *failing, size_t successes)
{
    failing->remaining = successes;
    failing->failures = 0;
    mrb->allocf = tb_parser_failing_allocf;
    mrb->allocf_ud = failing;
}

static void tb_parser_stop_failing(mrb_state *mrb)
{
    mrb->allocf = mrb_default_allocf;
    mrb->allocf_ud = NULL;
}

/* With no memory for its pool, there is no parser. */
TB_TEST(mruby_parser, a_parser_without_memory_is_null)
{
    mrb_state *mrb = tb_parser_open();
    tb_parser_failing failing = {0};
    tb_parser_fail_after(mrb, &failing, 0);
    struct mrb_parser_state *parser = mrb_parse_string(mrb, "x = 1", NULL);
    tb_parser_stop_failing(mrb);
    TB_TEST_EXPECT(parser == NULL);
    TB_TEST_EXPECT_UINT(failing.failures, >, 0);
    mrb_close(mrb);
}

/* Out of memory at any point of a parse after the parser exists, the parser
 * fails cleanly: it reports an error and has no tree, until there is memory
 * enough to succeed. The count starts past the parser's own two allocations
 * (its pool, then the pool's first page): mrb_parser_new() leaks the pool
 * when the second fails. */
TB_TEST(mruby_parser, a_parse_out_of_memory_fails_cleanly)
{
    static const char source[] =
        "def parser_memory(a, b = 2, *c, d:, **e, &f)\n"
        "  text = \"#{a} and #{b}\" + <<~EOS\n"
        "    heredoc #{c.size}\n"
        "  EOS\n"
        "  [a, b, c, d, e, f, :symbol_of_some_length, 'a string of some length too']\n"
        "end\n";
    mrb_state *mrb = tb_parser_open();
    tb_parser_failing failing = {0};
    bool saw_error = false;
    bool succeeded = false;
    for (size_t successes = TB_PARSER_OWN_ALLOCATIONS;
         successes < TB_PARSER_MAX_FAILURES && !succeeded; successes++)
    {
        tb_parser_fail_after(mrb, &failing, successes);
        struct mrb_parser_state *parser = mrb_parse_nstring(mrb, source, sizeof(source) - 1, NULL);
        tb_parser_stop_failing(mrb);
        mrb->exc = NULL;
        TB_TEST_REQUIRE(parser != NULL);
        if (parser->nerr > 0)
        {
            saw_error = true;
            TB_TEST_EXPECT(parser->tree == NULL);
        }
        else
        {
            TB_TEST_EXPECT(parser->tree != NULL);
            succeeded = failing.failures == 0;
        }
        mrb_parser_free(parser);
    }
    TB_TEST_EXPECT(saw_error);
    TB_TEST_EXPECT(succeeded);
    mrb_close(mrb);
}

/* With errors captured, running out of memory is reported as an error
 * without allocating: recording the message must not need the memory that
 * ran out, or the parser would fail again in its own handler, forever. */
TB_TEST(mruby_parser, a_parse_capturing_errors_out_of_memory_fails_cleanly)
{
    /* Enough statements that the parser's pool takes new pages as it goes:
     * running out of memory there is what reaches the parser's handler. */
    static const char line[] =
        "captured = [captured, \"#{captured} and more\", :symbol_of_length]\n";
    static char source[(sizeof(line) - 1) * TB_PARSER_POOL_PAGES_OF_LINES + 1];
    for (size_t index = 0; index < TB_PARSER_POOL_PAGES_OF_LINES; index++)
    {
        memcpy(source + index * (sizeof(line) - 1), line, sizeof(line) - 1);
    }
    mrb_state *mrb = tb_parser_open();
    tb_parser_failing failing = {0};
    bool saw_error = false;
    bool succeeded = false;
    for (size_t successes = TB_PARSER_OWN_ALLOCATIONS;
         successes < TB_PARSER_MAX_FAILURES && !succeeded; successes++)
    {
        mrb_ccontext *context = mrb_ccontext_new(mrb);
        TB_TEST_REQUIRE(context != NULL);
        context->capture_errors = TRUE;
        tb_parser_fail_after(mrb, &failing, successes);
        struct mrb_parser_state *parser =
            mrb_parse_nstring(mrb, source, sizeof(source) - 1, context);
        tb_parser_stop_failing(mrb);
        mrb->exc = NULL;
        mrb_ccontext_free(mrb, context);
        if (parser == NULL)
        {
            continue;
        }
        if (parser->nerr > 0)
        {
            TB_TEST_EXPECT(parser->tree == NULL);
            /* A failure in the parser's own pool is reported by message; one
             * in the state's allocator raises NoMemoryError, counted only. */
            if (tb_parser_contains(parser->error_buffer[0].message, "memory allocation error"))
            {
                saw_error = true;
            }
        }
        else
        {
            TB_TEST_EXPECT(parser->tree != NULL);
            succeeded = failing.failures == 0;
        }
        mrb_parser_free(parser);
    }
    TB_TEST_EXPECT(saw_error);
    TB_TEST_EXPECT(succeeded);
    mrb_close(mrb);
}

/* A context cannot keep a file name it has no memory for. */
TB_TEST(mruby_parser, a_context_file_name_out_of_memory_is_null)
{
    mrb_state *mrb = tb_parser_open();
    mrb_ccontext *context = mrb_ccontext_new(mrb);
    tb_parser_failing failing = {0};
    tb_parser_fail_after(mrb, &failing, 0);
    const char *name = mrb_ccontext_filename(mrb, context, "unkept.rb");
    tb_parser_stop_failing(mrb);
    TB_TEST_EXPECT(name == NULL);
    TB_TEST_EXPECT(context->filename == NULL);
    mrb_ccontext_free(mrb, context);
    mrb_close(mrb);
}

/* The parser's memory pool: allocations aligned within pages, resizing the
 * last allocation of a page in place, and failures reported as NULL. */
TB_TEST(mruby_parser, the_memory_pool_allocates_and_resizes)
{
    mrb_state *mrb = tb_parser_open();
    TB_TEST_EXPECT(mrb_mempool_alloc(NULL, 8) == NULL);
    TB_TEST_EXPECT(mrb_mempool_realloc(NULL, NULL, 0, 8) == NULL);
    mrb_mempool_close(NULL);

    mrb_mempool *pool = mrb_mempool_open(mrb);
    TB_TEST_REQUIRE(pool != NULL);
    char *first = (char *)mrb_mempool_alloc(pool, 5);
    TB_TEST_REQUIRE(first != NULL);
    memcpy(first, "abcd", 5);
    TB_TEST_EXPECT(mrb_mempool_realloc(pool, first, 5, 3) == first);

    /* The last allocation of a page grows in place while the page has room. */
    char *grown = (char *)mrb_mempool_realloc(pool, first, 5, 40);
    TB_TEST_EXPECT(grown == first);

    /* An earlier allocation moves, keeping its bytes. */
    char *second = (char *)mrb_mempool_alloc(pool, 16);
    TB_TEST_REQUIRE(second != NULL);
    char *moved = (char *)mrb_mempool_realloc(pool, first, 40, 80);
    TB_TEST_REQUIRE(moved != NULL);
    TB_TEST_EXPECT(moved != first);
    TB_TEST_EXPECT_STRING(moved, ==, "abcd");

    /* The last allocation moves to a page of its own when its page is full. */
    char *big = (char *)mrb_mempool_realloc(pool, moved, 80, 64000);
    TB_TEST_REQUIRE(big != NULL);
    TB_TEST_EXPECT(big != moved);
    TB_TEST_EXPECT_STRING(big, ==, "abcd");
    char *large = (char *)mrb_mempool_alloc(pool, 100000);
    TB_TEST_EXPECT(large != NULL);

    /* A last allocation resized from a size it was not given moves. */
    char *tail = (char *)mrb_mempool_alloc(pool, 16);
    TB_TEST_REQUIRE(tail != NULL);
    char *retail = (char *)mrb_mempool_realloc(pool, tail, 8, 24);
    TB_TEST_EXPECT(retail != NULL);
    TB_TEST_EXPECT(retail != tail);

    tb_parser_failing failing = {0};
    tb_parser_fail_after(mrb, &failing, 0);
    TB_TEST_EXPECT(mrb_mempool_alloc(pool, 70000) == NULL);
    TB_TEST_EXPECT(mrb_mempool_realloc(pool, second, 16, 90000) == NULL);
    TB_TEST_EXPECT(mrb_mempool_open(mrb) == NULL);
    tb_parser_stop_failing(mrb);
    mrb_mempool_close(pool);
    mrb_close(mrb);
}
