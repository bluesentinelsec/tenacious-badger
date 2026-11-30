/* The Ruby formatter (badger/ruby_format.h): parses the source with the
 * engine's mruby, lays it out, and keeps the layout only when the formatted
 * source compiles to the same program. */
#include "badger/ruby_format.h"

#include "ruby_format_internal.h"

#include "badger/array.h"
#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/sort.h"
#include "badger/str.h"
#include "badger/utf8.h"

#include <mruby.h>
#include <mruby/compile.h>
#include <mruby/error.h>
#include <mruby/internal.h>
#include <mruby/irep.h>
#include <mruby/proc.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* The parser counts lines in 16 bits. */
#define TB_RF_MAX_LINES UINT16_MAX

struct tb_ruby_format_output
{
    char *text;
    size_t length;
    bool changed;
    char *file;
    tb_array *diagnostics; /* tb_ruby_format_diagnostic */
    tb_array *messages;    /* char *: the diagnostics' messages, owned */
};

static void tb_rf_source_init(tb_rf_source *source, const char *text, size_t length);
static void tb_rf_source_release(tb_rf_source *source);

/* ---------------------------------------------------------------------------
 * Lines and columns.
 * ------------------------------------------------------------------------- */

static tb_array *tb_rf_find_line_starts(const char *text, size_t length)
{
    tb_array *starts = TB_ARRAY_CREATE(NULL, size_t);
    size_t first = 0;
    tb_array_push(starts, &first);
    for (size_t offset = 0; offset < length; offset++)
    {
        if (text[offset] == '\n')
        {
            size_t next = offset + 1;
            tb_array_push(starts, &next);
        }
    }
    return starts;
}

static size_t tb_rf_line_index(const tb_rf_source *source, size_t offset)
{
    const size_t *starts = TB_ARRAY_DATA(source->line_starts, size_t);
    size_t low = 0;
    size_t high = tb_array_length(source->line_starts);
    /* The last line whose start is at or before the offset. */
    while (high - low > 1)
    {
        size_t middle = low + (high - low) / 2;
        if (starts[middle] <= offset)
        {
            low = middle;
        }
        else
        {
            high = middle;
        }
    }
    return low;
}

uint32_t tb_rf_line_of(const tb_rf_source *source, size_t offset)
{
    return (uint32_t)(tb_rf_line_index(source, offset) + 1);
}

uint32_t tb_rf_column_of(const tb_rf_source *source, size_t offset)
{
    size_t line = tb_rf_line_index(source, offset);
    const size_t *starts = TB_ARRAY_DATA(source->line_starts, size_t);
    return (uint32_t)(offset - starts[line] + 1);
}

/* ---------------------------------------------------------------------------
 * Parsing and compiling.
 * ------------------------------------------------------------------------- */

/* One parse of a source: what a protected call fills in, outside the frame
 * that mruby may leave by a long jump. */
typedef struct tb_rf_compile_job
{
    const char *name;
    tb_rf_source *source;
    mrb_ccontext *context;
    struct mrb_parser_state *parser;
    struct RProc *program;
    bool syntax_error;
    uint32_t error_line;
    uint32_t error_column;
    char *error_message;
} tb_rf_compile_job;

static bool tb_rf_is_keyword(int kind)
{
    return kind >= MRB_TOKEN_CLASS && kind <= MRB_TOKEN_ENCODING;
}

static void tb_rf_collect_token(struct mrb_parser_state *parser,
                                const struct mrb_parser_token *reported, void *data)
{
    (void)parser;
    tb_rf_source *source = data;
    tb_rf_token token = {0};
    token.kind = reported->kind;
    token.begin = reported->begin;
    token.end = reported->end;
    token.state_before = reported->state_before;
    token.state_after = reported->state_after;
    token.in_condition = reported->in_condition;
    token.in_command_arguments = reported->in_command_arguments;
    /* After def, alias, a symbol's colon and their kin, a keyword is a name. */
    if (tb_rf_is_keyword(token.kind) && token.state_before == EXPR_FNAME)
    {
        token.kind = MRB_TOKEN_IDENTIFIER;
    }
    tb_array_push(source->tokens, &token);
}

/* Puts the tokens in the order of the source: the lexer reports a comment
 * it reads ahead of a newline before the newline. Nearly sorted, and kept
 * stable, so a comment stays before a newline that begins where it does. */
static void tb_rf_sort_tokens(tb_array *tokens)
{
    tb_rf_token *data = TB_ARRAY_DATA(tokens, tb_rf_token);
    size_t count = tb_array_length(tokens);
    for (size_t index = 1; index < count; index++)
    {
        tb_rf_token moving = data[index];
        size_t at = index;
        while (at > 0 && data[at - 1].begin > moving.begin)
        {
            data[at] = data[at - 1];
            at--;
        }
        data[at] = moving;
    }
}

static mrb_value tb_rf_run_compile_job(mrb_state *mrb, void *userdata)
{
    tb_rf_compile_job *job = userdata;
    job->context = mrb_ccontext_new(mrb);
    mrb_ccontext_filename(mrb, job->context, job->name);
    job->context->capture_errors = TRUE;
    job->context->no_exec = TRUE;
    job->parser = mrb_parser_new(mrb);
    if (job->parser == NULL)
    {
        mrb_raise_nomemory(mrb);
    }
    job->parser->s = job->source->text;
    job->parser->send = job->source->text + job->source->length;
    mrb_parser_set_token_hook(job->parser, tb_rf_collect_token, job->source);
    mrb_parser_parse(job->parser, job->context);
    tb_rf_sort_tokens(job->source->tokens);
    if (job->parser->nerr > 0 || job->parser->tree == NULL)
    {
        const struct mrb_parser_message *first = &job->parser->error_buffer[0];
        job->syntax_error = true;
        job->error_line = first->lineno;
        job->error_column = first->column > 0 ? (uint32_t)first->column : 0;
        job->error_message =
            tb_str_dup(NULL, first->message == NULL ? "syntax error" : first->message);
        return mrb_nil_value();
    }
    job->program = mrb_generate_code(mrb, job->parser);
    if (job->program == NULL)
    {
        job->syntax_error = true;
        job->error_message = tb_str_dup(NULL, "the source does not compile");
    }
    return mrb_nil_value();
}

/* Parses and compiles a source, collecting its tokens. Returns OK,
 * SYNTAX_ERROR with the job's error set, or NO_MEMORY. The program stays in
 * the state's arena until the caller restores it. */
static tb_ruby_format_result tb_rf_compile(mrb_state *mrb, tb_rf_compile_job *job)
{
    mrb_bool raised = FALSE;
    (void)mrb_protect_error(mrb, tb_rf_run_compile_job, job, &raised);
    if (job->parser != NULL)
    {
        mrb_parser_free(job->parser);
        job->parser = NULL;
    }
    if (job->context != NULL)
    {
        mrb_ccontext_free(mrb, job->context);
        job->context = NULL;
    }
    mrb->exc = NULL;
    if (raised)
    {
        return TB_RUBY_FORMAT_NO_MEMORY;
    }
    if (job->syntax_error)
    {
        return TB_RUBY_FORMAT_SYNTAX_ERROR;
    }
    return TB_RUBY_FORMAT_OK;
}

static bool tb_rf_pools_equal(const mrb_irep_pool *left, const mrb_irep_pool *right)
{
    if (left->tt != right->tt)
    {
        return false;
    }
    switch (left->tt & 7u)
    {
    case IREP_TT_INT32:
        return left->u.i32 == right->u.i32;
    case IREP_TT_INT64:
        return left->u.i64 == right->u.i64;
    case IREP_TT_FLOAT:
        return memcmp(&left->u.f, &right->u.f, sizeof(left->u.f)) == 0;
    default: {
        /* A string, or a big integer's digits: the length is above the type. */
        size_t length = (size_t)(left->tt >> 2);
        return memcmp(left->u.str, right->u.str, length) == 0;
    }
    }
}

/* Whether two compiled programs are the same, apart from what their debug
 * information says of lines. Both are of one state, so symbols compare. The
 * table of catch handlers follows the instructions. */
static bool tb_rf_ireps_equal(const mrb_irep *left, const mrb_irep *right)
{
    if (left->nlocals != right->nlocals || left->nregs != right->nregs ||
        left->clen != right->clen || left->flags != right->flags || left->ilen != right->ilen ||
        left->plen != right->plen || left->slen != right->slen || left->rlen != right->rlen)
    {
        return false;
    }
    if (memcmp(left->iseq, right->iseq, left->ilen) != 0)
    {
        return false;
    }
    size_t handlers = (size_t)left->clen * sizeof(struct mrb_irep_catch_handler);
    if (handlers > 0 && memcmp(left->iseq + left->ilen, right->iseq + right->ilen, handlers) != 0)
    {
        return false;
    }
    for (size_t index = 0; index < left->plen; index++)
    {
        if (!tb_rf_pools_equal(&left->pool[index], &right->pool[index]))
        {
            return false;
        }
    }
    if (left->slen > 0 && memcmp(left->syms, right->syms, left->slen * sizeof(mrb_sym)) != 0)
    {
        return false;
    }
    /* lv names the locals after self. */
    size_t locals = left->nlocals > 0 ? (size_t)left->nlocals - 1 : 0;
    if (locals > 0 && (left->lv == NULL) != (right->lv == NULL))
    {
        return false;
    }
    if (locals > 0 && left->lv != NULL &&
        memcmp(left->lv, right->lv, locals * sizeof(mrb_sym)) != 0)
    {
        return false;
    }
    for (size_t index = 0; index < left->rlen; index++)
    {
        if (!tb_rf_ireps_equal(left->reps[index], right->reps[index]))
        {
            return false;
        }
    }
    return true;
}

bool tb_rf_same_program(const char *left, size_t left_length, const char *right,
                        size_t right_length)
{
    bool same = false;
    tb_rf_source first = {0};
    tb_rf_source second = {0};
    tb_rf_compile_job first_job = {0};
    tb_rf_compile_job second_job = {0};
    mrb_state *mrb = mrb_open_core(NULL, NULL);
    if (mrb == NULL)
    {
        return false;
    }
    tb_rf_source_init(&first, left, left_length);
    tb_rf_source_init(&second, right, right_length);
    first_job.name = "(program)";
    first_job.source = &first;
    second_job.name = "(program)";
    second_job.source = &second;
    if (tb_rf_compile(mrb, &first_job) == TB_RUBY_FORMAT_OK &&
        tb_rf_compile(mrb, &second_job) == TB_RUBY_FORMAT_OK)
    {
        same = tb_rf_ireps_equal(first_job.program->body.irep, second_job.program->body.irep);
    }
    tb_free(first_job.error_message);
    tb_free(second_job.error_message);
    tb_rf_source_release(&first);
    tb_rf_source_release(&second);
    mrb_close(mrb);
    return same;
}

/* ---------------------------------------------------------------------------
 * The output.
 * ------------------------------------------------------------------------- */

static tb_ruby_format_output *tb_rf_output_create(const char *file)
{
    tb_ruby_format_output *output = TB_NEW(tb_ruby_format_output);
    output->file = tb_str_dup(NULL, file == NULL ? "" : file);
    output->diagnostics = TB_ARRAY_CREATE(NULL, tb_ruby_format_diagnostic);
    output->messages = TB_ARRAY_CREATE(NULL, char *);
    return output;
}

static void tb_rf_output_set_text(tb_ruby_format_output *output, const char *text, size_t length)
{
    tb_free(output->text);
    output->text = tb_malloc(length + 1);
    if (length > 0)
    {
        memcpy(output->text, text, length);
    }
    output->text[length] = '\0';
    output->length = length;
}

static void tb_rf_output_add(tb_ruby_format_output *output, uint32_t line, uint32_t column,
                             const char *rule, const char *message)
{
    tb_ruby_format_diagnostic diagnostic = {0};
    diagnostic.file = output->file;
    diagnostic.line = line;
    diagnostic.column = column;
    diagnostic.rule = rule;
    char *owned = tb_str_dup(NULL, message);
    tb_array_push(output->messages, &owned);
    diagnostic.message = owned;
    tb_array_push(output->diagnostics, &diagnostic);
}

static int tb_rf_compare_diagnostics(const void *left, const void *right, void *context)
{
    (void)context;
    const tb_ruby_format_diagnostic *first = left;
    const tb_ruby_format_diagnostic *second = right;
    if (first->line != second->line)
    {
        return first->line < second->line ? -1 : 1;
    }
    if (first->column != second->column)
    {
        return first->column < second->column ? -1 : 1;
    }
    return tb_str_compare(first->rule, second->rule);
}

/* ---------------------------------------------------------------------------
 * Formatting.
 * ------------------------------------------------------------------------- */

/* The source with its lines ending in "\n" alone, as the parser's token
 * offsets require. */
static tb_array *tb_rf_normalize_newlines(const char *source, size_t length)
{
    tb_array *text = TB_ARRAY_CREATE(NULL, char);
    tb_array_reserve(text, length + 1);
    for (size_t offset = 0; offset < length; offset++)
    {
        bool carriage_return_of_newline =
            source[offset] == '\r' && offset + 1 < length && source[offset + 1] == '\n';
        if (!carriage_return_of_newline)
        {
            tb_array_push(text, &source[offset]);
        }
    }
    return text;
}

static void tb_rf_source_init(tb_rf_source *source, const char *text, size_t length)
{
    source->text = text;
    source->length = length;
    source->tokens = TB_ARRAY_CREATE(NULL, tb_rf_token);
    source->line_starts = tb_rf_find_line_starts(text, length);
}

static void tb_rf_source_release(tb_rf_source *source)
{
    tb_array_destroy(source->tokens);
    tb_array_destroy(source->line_starts);
    source->tokens = NULL;
    source->line_starts = NULL;
}

/* What one attempt to lay out and check a source gave. */
typedef enum tb_rf_attempt
{
    TB_RF_ATTEMPT_KEPT,      /* the layout compiles to the same program */
    TB_RF_ATTEMPT_DIFFERENT, /* it does not, or does not lay out */
    TB_RF_ATTEMPT_NO_MEMORY,
} tb_rf_attempt;

/* Lays out the input at a level, and compiles the result. On KEPT, laid_out
 * holds the result and source describes it, with its tokens. */
static tb_rf_attempt tb_rf_try_level(mrb_state *mrb, const char *name, const tb_rf_source *input,
                                     const struct RProc *program, tb_rf_level level,
                                     tb_array *laid_out, tb_rf_source *source)
{
    tb_array_clear(laid_out);
    if (!tb_rf_layout(input, level, laid_out))
    {
        return TB_RF_ATTEMPT_DIFFERENT;
    }
    tb_rf_source_init(source, TB_ARRAY_DATA(laid_out, char), tb_array_length(laid_out));
    int arena = mrb_gc_arena_save(mrb);
    tb_rf_compile_job job = {0};
    job.name = name;
    job.source = source;
    tb_ruby_format_result compiled = tb_rf_compile(mrb, &job);
    tb_rf_attempt attempt = TB_RF_ATTEMPT_DIFFERENT;
    if (compiled == TB_RUBY_FORMAT_NO_MEMORY)
    {
        attempt = TB_RF_ATTEMPT_NO_MEMORY;
    }
    else if (compiled == TB_RUBY_FORMAT_OK &&
             tb_rf_ireps_equal(program->body.irep, job.program->body.irep))
    {
        attempt = TB_RF_ATTEMPT_KEPT;
    }
    tb_free(job.error_message);
    mrb_gc_arena_restore(mrb, arena);
    if (attempt != TB_RF_ATTEMPT_KEPT)
    {
        tb_rf_source_release(source);
    }
    return attempt;
}

/* The layouts to try, the first that keeps the program winning. */
static const tb_rf_level tb_rf_levels[] = {TB_RF_LEVEL_FULL, TB_RF_LEVEL_KEEP_LINES};

/* Formats normalized input in a state, and fills the output. */
static tb_ruby_format_result tb_rf_format_in_state(mrb_state *mrb, const char *name,
                                                   const tb_array *normalized,
                                                   tb_ruby_format_output *output)
{
    tb_ruby_format_result result = TB_RUBY_FORMAT_OK;
    tb_rf_source input = {0};
    tb_rf_source formatted = {0};
    tb_rf_compile_job job = {0};
    tb_rf_attempt attempt = TB_RF_ATTEMPT_DIFFERENT;
    int arena = mrb_gc_arena_save(mrb);
    tb_array *laid_out = TB_ARRAY_CREATE(NULL, char);
    tb_rf_source_init(&input, TB_ARRAY_DATA(normalized, char), tb_array_length(normalized));
    if (tb_array_length(input.line_starts) > TB_RF_MAX_LINES)
    {
        result = TB_RUBY_FORMAT_TOO_LARGE;
        tb_rf_output_add(output, 0, 0, "too-large",
                         "the file has more lines than the parser counts, 65535");
        goto cleanup;
    }
    job.name = name;
    job.source = &input;
    result = tb_rf_compile(mrb, &job);
    if (result == TB_RUBY_FORMAT_SYNTAX_ERROR)
    {
        tb_rf_output_add(output, job.error_line, job.error_column, "syntax-error",
                         job.error_message);
    }
    if (result != TB_RUBY_FORMAT_OK)
    {
        goto cleanup;
    }
    for (size_t index = 0; index < sizeof(tb_rf_levels) / sizeof(tb_rf_levels[0]); index++)
    {
        attempt = tb_rf_try_level(mrb, name, &input, job.program, tb_rf_levels[index], laid_out,
                                  &formatted);
        if (attempt != TB_RF_ATTEMPT_DIFFERENT)
        {
            break;
        }
    }
    if (attempt == TB_RF_ATTEMPT_NO_MEMORY)
    {
        result = TB_RUBY_FORMAT_NO_MEMORY;
        goto cleanup;
    }
    if (attempt == TB_RF_ATTEMPT_DIFFERENT)
    {
        result = TB_RUBY_FORMAT_UNSAFE;
        tb_rf_output_add(output, 0, 0, "unsafe",
                         "no layout keeps what the program does; the file is left as it is");
        goto cleanup;
    }
    tb_rf_output_set_text(output, formatted.text, formatted.length);
    tb_rf_check_rules(&formatted, output->file, output->diagnostics, output->messages);
    tb_rf_source_release(&formatted);

cleanup:
    mrb_gc_arena_restore(mrb, arena);
    tb_free(job.error_message);
    tb_rf_source_release(&input);
    tb_array_destroy(laid_out);
    return result;
}

tb_ruby_format_result tb_ruby_format_source(const char *file, const char *source, size_t length,
                                            tb_ruby_format_output **output)
{
    TB_ASSERT(output != NULL);
    TB_ASSERT(source != NULL || length == 0);
    tb_ruby_format_output *made = tb_rf_output_create(file);
    tb_rf_output_set_text(made, source, length);
    *output = made;

    size_t error = 0;
    tb_ruby_format_result result = TB_RUBY_FORMAT_NO_MEMORY;
    tb_array *normalized = NULL;
    mrb_state *mrb = NULL;
    if (length > 0 && !tb_utf8_validate(source, length, &error))
    {
        tb_rf_source where = {0};
        where.text = source;
        where.length = length;
        where.line_starts = tb_rf_find_line_starts(source, length);
        tb_rf_output_add(made, tb_rf_line_of(&where, error), tb_rf_column_of(&where, error),
                         "encoding", "the file is not UTF-8");
        tb_array_destroy(where.line_starts);
        return TB_RUBY_FORMAT_INVALID;
    }

    normalized = tb_rf_normalize_newlines(source, length);
    mrb = mrb_open_core(NULL, NULL);
    if (mrb == NULL)
    {
        tb_rf_output_add(made, 0, 0, "no-memory", "the parser could not have its memory");
        goto cleanup;
    }
    result = tb_rf_format_in_state(mrb, made->file[0] == '\0' ? "(source)" : made->file, normalized,
                                   made);
    if (result == TB_RUBY_FORMAT_NO_MEMORY)
    {
        tb_rf_output_add(made, 0, 0, "no-memory", "the parser could not have its memory");
    }
    mrb_close(mrb);

cleanup:
    tb_array_destroy(normalized);
    if (result != TB_RUBY_FORMAT_OK)
    {
        tb_rf_output_set_text(made, source, length);
    }
    made->changed =
        made->length != length || (length > 0 && memcmp(made->text, source, length) != 0);
    if (tb_array_length(made->diagnostics) > 1)
    {
        tb_sort_stable(tb_array_data(made->diagnostics), tb_array_length(made->diagnostics),
                       sizeof(tb_ruby_format_diagnostic), tb_rf_compare_diagnostics, NULL, NULL);
    }
    return result;
}

void tb_ruby_format_destroy(tb_ruby_format_output *output)
{
    if (output == NULL)
    {
        return;
    }
    size_t count = tb_array_length(output->messages);
    for (size_t index = 0; index < count; index++)
    {
        tb_str_free(NULL, *TB_ARRAY_AT(output->messages, char *, index));
    }
    tb_array_destroy(output->messages);
    tb_array_destroy(output->diagnostics);
    tb_str_free(NULL, output->file);
    tb_free(output->text);
    tb_free(output);
}

const char *tb_ruby_format_text(const tb_ruby_format_output *output, size_t *length)
{
    TB_ASSERT(output != NULL);
    TB_ASSERT(length != NULL);
    *length = output->length;
    return output->text;
}

bool tb_ruby_format_changed(const tb_ruby_format_output *output)
{
    TB_ASSERT(output != NULL);
    return output->changed;
}

size_t tb_ruby_format_diagnostic_count(const tb_ruby_format_output *output)
{
    TB_ASSERT(output != NULL);
    return tb_array_length(output->diagnostics);
}

const tb_ruby_format_diagnostic *tb_ruby_format_diagnostic_at(const tb_ruby_format_output *output,
                                                              size_t index)
{
    TB_ASSERT(output != NULL);
    TB_ASSERT(index < tb_array_length(output->diagnostics));
    return TB_ARRAY_AT(output->diagnostics, tb_ruby_format_diagnostic, index);
}

const char *tb_ruby_format_result_name(tb_ruby_format_result result)
{
    switch (result)
    {
    case TB_RUBY_FORMAT_OK:
        return "ok";
    case TB_RUBY_FORMAT_INVALID:
        return "invalid argument";
    case TB_RUBY_FORMAT_SYNTAX_ERROR:
        return "syntax error";
    case TB_RUBY_FORMAT_UNSAFE:
        return "unsafe";
    case TB_RUBY_FORMAT_NO_MEMORY:
        return "out of memory";
    case TB_RUBY_FORMAT_TOO_LARGE:
        return "too large";
    }
    return "unknown result";
}
