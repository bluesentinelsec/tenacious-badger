/* badger/ruby_format.h over every Ruby file of the project: the demos', the
 * runtime's own (mrblib and the gems), and the tests' (mruby's suites, which
 * use every form of the language). For each, formatting must succeed, keep
 * the program, keep every comment, and be idempotent. The suites are not
 * written in the project's style, which makes them the harder test. */
#include "badger/test.h"
#include "test_data.h"

#include "badger/array.h"
#include "badger/fmt.h"
#include "badger/ruby_format.h"

#include "ruby_format/ruby_format_internal.h"

#include <mruby.h>
#include <mruby/compile.h>

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

extern const tb_test_file tb_ruby_demo_files[];
extern const size_t tb_ruby_demo_files_count;
extern const tb_test_file tb_ruby_runtime_files[];
extern const size_t tb_ruby_runtime_files_count;
extern const tb_test_file tb_ruby_test_data_files[];
extern const size_t tb_ruby_test_data_files_count;

/* A comment's text, less the spaces and carriage return after it, which the
 * layout drops. */
typedef struct corpus_comment
{
    size_t begin;
    size_t length;
} corpus_comment;

typedef struct corpus_comments
{
    const char *text;
    tb_array *comments; /* corpus_comment */
} corpus_comments;

static void corpus_collect_comment(struct mrb_parser_state *parser,
                                   const struct mrb_parser_token *token, void *data)
{
    (void)parser;
    corpus_comments *found = (corpus_comments *)data;
    if (token->kind != MRB_TOKEN_COMMENT && token->kind != MRB_TOKEN_EMBEDDED_DOCUMENT)
    {
        return;
    }
    corpus_comment comment = {token->begin, token->end - token->begin};
    while (comment.length > 0 && (found->text[comment.begin + comment.length - 1] == ' ' ||
                                  found->text[comment.begin + comment.length - 1] == '\t' ||
                                  found->text[comment.begin + comment.length - 1] == '\r'))
    {
        comment.length--;
    }
    tb_array_push(found->comments, &comment);
}

/* The comments of a source, in order, as the engine's parser reads them. */
static tb_array *corpus_comments_of(const char *text, size_t length)
{
    corpus_comments found = {text, TB_ARRAY_CREATE(NULL, corpus_comment)};
    mrb_state *mrb = mrb_open_core(NULL, NULL);
    TB_TEST_REQUIRE_POINTER(mrb, !=, NULL);
    mrb_ccontext *context = mrb_ccontext_new(mrb);
    context->capture_errors = TRUE;
    struct mrb_parser_state *parser = mrb_parser_new(mrb);
    parser->s = text;
    parser->send = text + length;
    mrb_parser_set_token_hook(parser, corpus_collect_comment, &found);
    mrb_parser_parse(parser, context);
    mrb_parser_free(parser);
    mrb_ccontext_free(mrb, context);
    mrb_close(mrb);
    return found.comments;
}

static bool corpus_same_comments(const char *before, size_t before_length, const char *after,
                                 size_t after_length)
{
    tb_array *first = corpus_comments_of(before, before_length);
    tb_array *second = corpus_comments_of(after, after_length);
    bool same = tb_array_length(first) == tb_array_length(second);
    for (size_t index = 0; same && index < tb_array_length(first); index++)
    {
        const corpus_comment *one = TB_ARRAY_AT(first, corpus_comment, index);
        const corpus_comment *other = TB_ARRAY_AT(second, corpus_comment, index);
        same = one->length == other->length &&
               memcmp(before + one->begin, after + other->begin, one->length) == 0;
    }
    tb_array_destroy(first);
    tb_array_destroy(second);
    return same;
}

/* Formats one file twice and checks every promise; returns whether it held them. */
static bool corpus_check(const char *directory, const tb_test_file *file)
{
    const char *formatted = NULL;
    const char *source = (const char *)file->bytes;
    size_t length = 0;
    bool kept = true;
    tb_ruby_format_output *once = NULL;
    tb_ruby_format_output *twice = NULL;
    tb_ruby_format_result result = tb_ruby_format_source(file->name, source, file->length, &once);
    if (result == TB_RUBY_FORMAT_SYNTAX_ERROR)
    {
        /* A file that tests what the engine makes of a syntax error: the
         * formatter refuses it too, and leaves it as it is. */
        kept = !tb_ruby_format_changed(once) && tb_ruby_format_diagnostic_count(once) == 1;
        goto cleanup;
    }
    if (result != TB_RUBY_FORMAT_OK)
    {
        tb_fmt_print("%s/%s: %s\n", directory, file->name, tb_ruby_format_result_name(result));
        kept = false;
        goto cleanup;
    }
    formatted = tb_ruby_format_text(once, &length);
    if (!tb_rf_same_program(source, file->length, formatted, length))
    {
        tb_fmt_print("%s/%s: the formatted file is another program\n", directory, file->name);
        kept = false;
    }
    if (!corpus_same_comments(source, file->length, formatted, length))
    {
        tb_fmt_print("%s/%s: the formatted file's comments differ\n", directory, file->name);
        kept = false;
    }
    result = tb_ruby_format_source(file->name, formatted, length, &twice);
    if (result != TB_RUBY_FORMAT_OK || tb_ruby_format_changed(twice))
    {
        size_t again_length = 0;
        const char *again = tb_ruby_format_text(twice, &again_length);
        size_t line = 1;
        for (size_t offset = 0;
             offset < length && offset < again_length && formatted[offset] == again[offset];
             offset++)
        {
            line += formatted[offset] == '\n' ? 1u : 0u;
        }
        tb_fmt_print("%s/%s: formatting it again changes line %u\n", directory, file->name,
                     (unsigned)line);
        kept = false;
    }

cleanup:
    tb_ruby_format_destroy(once);
    tb_ruby_format_destroy(twice);
    return kept;
}

static void corpus_check_all(const char *directory, const tb_test_file *files, size_t count)
{
    size_t failed = 0;
    for (size_t index = 0; index < count; index++)
    {
        if (!corpus_check(directory, &files[index]))
        {
            failed++;
        }
    }
    TB_TEST_EXPECT_UINT(failed, ==, 0);
}

TB_TEST(ruby_format_corpus, the_demos_ruby_formats_idempotently_and_keeps_its_meaning)
{
    TB_TEST_REQUIRE_UINT(tb_ruby_demo_files_count, >=, 1);
    corpus_check_all("demo", tb_ruby_demo_files, tb_ruby_demo_files_count);
}

TB_TEST(ruby_format_corpus, the_runtimes_ruby_formats_idempotently_and_keeps_its_meaning)
{
    TB_TEST_REQUIRE_UINT(tb_ruby_runtime_files_count, >=, 1);
    corpus_check_all("src", tb_ruby_runtime_files, tb_ruby_runtime_files_count);
}

TB_TEST(ruby_format_corpus, the_tests_ruby_formats_idempotently_and_keeps_its_meaning)
{
    TB_TEST_REQUIRE_UINT(tb_ruby_test_data_files_count, >=, 1);
    corpus_check_all("tests/data", tb_ruby_test_data_files, tb_ruby_test_data_files_count);
}
