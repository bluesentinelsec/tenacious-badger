/* The documentation extractor (badger/doc.h): reads a Ruby source with the
 * engine's own mruby parser, whose token hook reports every token and
 * comment, and finds in the tokens what the source declares, with the doc
 * comment above each declaration.
 *
 * The parser checks the grammar; the extractor only follows the tokens it
 * read. It keeps a stack of what each `end` closes, so that it knows whether
 * a token is in a module or class body, where declarations are, or in a
 * method, block or condition, where they are not. */
#include "doc_internal.h"

#include "badger/array.h"
#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/utf8.h"

#include <mruby.h>
#include <mruby/compile.h>
#include <mruby/error.h>
#include <mruby/internal.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* The parser counts lines in 16 bits. */
#define TB_DOC_MAX_LINES UINT16_MAX
/* The most bytes of a constant's value, or of a call's arguments, that a
 * declaration shows before it is cut. */
#define TB_DOC_MAX_VALUE_BYTES 72
/* No line of the source. */
#define TB_DOC_NO_TOKEN SIZE_MAX

/* One token, comment or embedded document, as the parser reported it. */
typedef struct tb_doc_token
{
    int kind;
    size_t begin;
    size_t end;
} tb_doc_token;

/* ---------------------------------------------------------------------------
 * Parsing.
 * ------------------------------------------------------------------------- */

typedef struct tb_doc_parse_job
{
    const char *name;
    const char *text;
    size_t length;
    tb_array *tokens; /* tb_doc_token */
    mrb_ccontext *context;
    struct mrb_parser_state *parser;
    bool syntax_error;
    uint32_t error_line;
    char *error_message;
} tb_doc_parse_job;

static bool tb_doc_is_keyword(int kind)
{
    return kind >= MRB_TOKEN_CLASS && kind <= MRB_TOKEN_ENCODING;
}

static void tb_doc_collect_token(struct mrb_parser_state *parser,
                                 const struct mrb_parser_token *reported, void *data)
{
    (void)parser;
    tb_array *tokens = (tb_array *)data;
    tb_doc_token token = {0};
    token.kind = reported->kind;
    token.begin = reported->begin;
    token.end = reported->end;
    /* After def, alias, a symbol's colon and their kin, a keyword is a name:
     * `def self.end`, `:class`. */
    if (tb_doc_is_keyword(token.kind) && reported->state_before == EXPR_FNAME)
    {
        token.kind = MRB_TOKEN_IDENTIFIER;
    }
    tb_array_push(tokens, &token);
}

/* Puts the tokens in the order of the source: the lexer reports a comment it
 * reads ahead of a newline before the newline. Nearly sorted, and kept
 * stable. */
static void tb_doc_sort_tokens(tb_array *tokens)
{
    tb_doc_token *data = TB_ARRAY_DATA(tokens, tb_doc_token);
    size_t count = tb_array_length(tokens);
    for (size_t index = 1; index < count; index++)
    {
        tb_doc_token moving = data[index];
        size_t at = index;
        while (at > 0 && data[at - 1].begin > moving.begin)
        {
            data[at] = data[at - 1];
            at--;
        }
        data[at] = moving;
    }
}

static mrb_value tb_doc_run_parse_job(mrb_state *mrb, void *userdata)
{
    tb_doc_parse_job *job = (tb_doc_parse_job *)userdata;
    job->context = mrb_ccontext_new(mrb);
    mrb_ccontext_filename(mrb, job->context, job->name);
    job->context->capture_errors = TRUE;
    job->context->no_exec = TRUE;
    job->parser = mrb_parser_new(mrb);
    if (job->parser == NULL)
    {
        mrb_raise_nomemory(mrb);
    }
    job->parser->s = job->text;
    job->parser->send = job->text + job->length;
    mrb_parser_set_token_hook(job->parser, tb_doc_collect_token, job->tokens);
    mrb_parser_parse(job->parser, job->context);
    tb_doc_sort_tokens(job->tokens);
    if (job->parser->nerr > 0 || job->parser->tree == NULL)
    {
        const struct mrb_parser_message *first = &job->parser->error_buffer[0];
        job->syntax_error = true;
        job->error_line = first->lineno;
        job->error_message =
            tb_str_dup(NULL, first->message == NULL ? "syntax error" : first->message);
    }
    return mrb_nil_value();
}

/* Parses the job's text, collecting its tokens. Returns OK, SYNTAX_ERROR
 * with the job's error set, or NO_MEMORY. */
static tb_doc_result tb_doc_parse(tb_doc_parse_job *job)
{
    mrb_state *mrb = mrb_open_core(NULL, NULL);
    if (mrb == NULL)
    {
        return TB_DOC_NO_MEMORY;
    }
    mrb_bool raised = FALSE;
    (void)mrb_protect_error(mrb, tb_doc_run_parse_job, job, &raised);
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
    mrb_close(mrb);
    if (raised)
    {
        return TB_DOC_NO_MEMORY;
    }
    if (job->syntax_error)
    {
        return TB_DOC_SYNTAX_ERROR;
    }
    return TB_DOC_OK;
}

/* ---------------------------------------------------------------------------
 * The walk over the tokens.
 * ------------------------------------------------------------------------- */

/* What an `end` closes. */
typedef enum tb_doc_frame_kind
{
    TB_DOC_FRAME_TOP,       /* the file: declarations at the top level */
    TB_DOC_FRAME_NAMESPACE, /* a module or class body */
    TB_DOC_FRAME_SINGLETON, /* `class << self`: its defs are class methods */
    TB_DOC_FRAME_OTHER,     /* a method, block, condition or loop: no declarations */
} tb_doc_frame_kind;

typedef struct tb_doc_frame
{
    tb_doc_frame_kind kind;
    tb_doc_entry *entry;  /* the module or class; NULL at the top */
    tb_doc_access access; /* what `private` and its kin set for the defs after them */
    size_t depth;         /* the brackets open where the frame began */
    tb_doc_entry *closes; /* what its `end` ends, declared on closes_line; NULL for nothing */
    uint32_t closes_line;
} tb_doc_frame;

/* An access set by name, as `private(:name)` does, applied after the file. */
typedef struct tb_doc_access_change
{
    const tb_doc_entry *parent;
    tb_doc_kind kind;
    char *name;
    tb_doc_access access;
} tb_doc_access_change;

typedef struct tb_doc_walker
{
    tb_doc_index *index;
    const char *file;
    bool internal;
    const char *text;
    size_t length;
    const tb_doc_token *tokens;
    size_t count;
    tb_array *line_starts;   /* size_t: the offset of each line's first byte */
    tb_array *comment_lines; /* size_t: the comment alone on each line, from line 1, or none */
    tb_array *frames;        /* tb_doc_frame */
    tb_array *changes;       /* tb_doc_access_change */
    size_t depth;            /* brackets open */
    /* A def that `private def` and its kin declare, with their access and line. */
    size_t modified_def;
    tb_doc_access modified_access;
    uint32_t modified_line;
} tb_doc_walker;

static bool tb_doc_is_comment(int kind)
{
    return kind == MRB_TOKEN_COMMENT || kind == MRB_TOKEN_EMBEDDED_DOCUMENT;
}

static bool tb_doc_opens_bracket(int kind)
{
    return kind == '(' || kind == '[' || kind == '{' || kind == MRB_TOKEN_LPAREN ||
           kind == MRB_TOKEN_LPAREN_ARG || kind == MRB_TOKEN_LBRACK || kind == MRB_TOKEN_LBRACE ||
           kind == MRB_TOKEN_LBRACE_ARG || kind == MRB_TOKEN_LAMBEG ||
           kind == MRB_TOKEN_STRING_PART || kind == MRB_TOKEN_HD_STRING_PART;
}

static bool tb_doc_closes_bracket(int kind)
{
    return kind == ')' || kind == ']' || kind == '}';
}

static bool tb_doc_opens_parenthesis(int kind)
{
    return kind == '(' || kind == MRB_TOKEN_LPAREN || kind == MRB_TOKEN_LPAREN_ARG;
}

static bool tb_doc_ends_statement(int kind)
{
    return kind == '\n' || kind == ';';
}

/* A keyword whose body an `end` closes, other than module, class and def. */
static bool tb_doc_opens_body(int kind)
{
    switch (kind)
    {
    case MRB_TOKEN_BEGIN:
    case MRB_TOKEN_IF:
    case MRB_TOKEN_UNLESS:
    case MRB_TOKEN_WHILE:
    case MRB_TOKEN_UNTIL:
    case MRB_TOKEN_FOR:
    case MRB_TOKEN_CASE:
    case MRB_TOKEN_DO:
    case MRB_TOKEN_DO_BLOCK:
    case MRB_TOKEN_DO_LAMBDA:
        return true;
    default:
        return false;
    }
}

static const tb_doc_token *tb_doc_token_at(const tb_doc_walker *walker, size_t position)
{
    return &walker->tokens[position];
}

/* The next token after position that is not a comment; count at the end. */
static size_t tb_doc_next(const tb_doc_walker *walker, size_t position)
{
    size_t next = position + 1;
    while (next < walker->count && tb_doc_is_comment(walker->tokens[next].kind))
    {
        next++;
    }
    return next;
}

static int tb_doc_kind_at(const tb_doc_walker *walker, size_t position)
{
    if (position >= walker->count)
    {
        return '\n';
    }
    return walker->tokens[position].kind;
}

static bool tb_doc_text_is(const tb_doc_walker *walker, size_t position, const char *word)
{
    if (position >= walker->count)
    {
        return false;
    }
    const tb_doc_token *token = tb_doc_token_at(walker, position);
    size_t length = token->end - token->begin;
    return length == tb_str_length(word) && memcmp(walker->text + token->begin, word, length) == 0;
}

static char *tb_doc_token_text(const tb_doc_walker *walker, size_t position)
{
    const tb_doc_token *token = tb_doc_token_at(walker, position);
    return tb_str_sub(NULL, walker->text, token->begin, token->end);
}

static uint32_t tb_doc_line_of(const tb_doc_walker *walker, size_t offset)
{
    const size_t *starts = TB_ARRAY_DATA(walker->line_starts, size_t);
    size_t low = 0;
    size_t high = tb_array_length(walker->line_starts);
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
    return (uint32_t)(low + 1);
}

/* The token that closes the bracket opened at position, or count. */
static size_t tb_doc_matching_close(const tb_doc_walker *walker, size_t position)
{
    size_t depth = 0;
    for (size_t at = position; at < walker->count; at++)
    {
        int kind = walker->tokens[at].kind;
        if (tb_doc_opens_bracket(kind))
        {
            depth++;
        }
        else if (tb_doc_closes_bracket(kind))
        {
            depth--;
            if (depth == 0)
            {
                return at;
            }
        }
    }
    return walker->count;
}

/* Where the statement from position ends: its newline or semicolon outside
 * brackets, or the bracket that closes around it. */
static size_t tb_doc_statement_end(const tb_doc_walker *walker, size_t position)
{
    size_t depth = 0;
    for (size_t at = position; at < walker->count; at++)
    {
        int kind = walker->tokens[at].kind;
        if (tb_doc_opens_bracket(kind))
        {
            depth++;
        }
        else if (tb_doc_closes_bracket(kind))
        {
            if (depth == 0)
            {
                return at;
            }
            depth--;
        }
        else if (depth == 0 && tb_doc_ends_statement(kind))
        {
            return at;
        }
    }
    return walker->count;
}

/* The source of the tokens [first, last), on one line: a gap between tokens
 * that holds a line break, or a comment, is one space, or none inside a
 * bracket; any other gap is kept as written. */
static void tb_doc_append_span(const tb_doc_walker *walker, size_t first, size_t last,
                               tb_array *out)
{
    bool broken = false;
    size_t previous_end = TB_DOC_NO_TOKEN;
    for (size_t at = first; at < last && at < walker->count; at++)
    {
        const tb_doc_token *token = tb_doc_token_at(walker, at);
        if (tb_doc_is_comment(token->kind) || token->kind == '\n')
        {
            broken = true;
            continue;
        }
        if (previous_end != TB_DOC_NO_TOKEN)
        {
            const char *gap = walker->text + previous_end;
            size_t gap_length = token->begin - previous_end;
            if (memchr(gap, '\n', gap_length) != NULL)
            {
                broken = true;
            }
            if (broken)
            {
                size_t length = tb_array_length(out);
                char last_written = length == 0 ? '\0' : *TB_ARRAY_AT(out, char, length - 1);
                char next = walker->text[token->begin];
                bool tight = last_written == '(' || last_written == '[' || next == ')' ||
                             next == ']' || next == ',';
                if (!tight)
                {
                    char space = ' ';
                    tb_array_push(out, &space);
                }
            }
            else
            {
                tb_array_append(out, gap, gap_length);
            }
        }
        tb_array_append(out, walker->text + token->begin, token->end - token->begin);
        previous_end = token->end;
        broken = false;
    }
}

/* Cuts text over the most a declaration shows at a character's boundary,
 * and ends it in "...". */
static void tb_doc_cut(tb_array *text)
{
    size_t length = tb_array_length(text);
    if (length <= TB_DOC_MAX_VALUE_BYTES)
    {
        return;
    }
    const char *bytes = TB_ARRAY_DATA(text, char);
    size_t boundary = TB_DOC_MAX_VALUE_BYTES;
    while (boundary > 0 && ((unsigned char)bytes[boundary] & 0xC0u) == 0x80u)
    {
        boundary--;
    }
    tb_array_resize(text, boundary);
    tb_array_append(text, "...", 3);
}

/* The array's bytes as a terminated string on the heap; the array is
 * destroyed. */
static char *tb_doc_finish(tb_array *text)
{
    char terminator = '\0';
    tb_array_push(text, &terminator);
    char *string = tb_str_dup(NULL, TB_ARRAY_DATA(text, char));
    tb_array_destroy(text);
    return string;
}

static char *tb_doc_span(const tb_doc_walker *walker, size_t first, size_t last)
{
    tb_array *text = TB_ARRAY_CREATE(NULL, char);
    tb_doc_append_span(walker, first, last, text);
    return tb_doc_finish(text);
}

/* ---------------------------------------------------------------------------
 * Doc comments.
 * ------------------------------------------------------------------------- */

static bool tb_doc_is_blank(char character)
{
    return character == ' ' || character == '\t';
}

/* Notes each comment that is alone on its line. */
static void tb_doc_find_comment_lines(tb_doc_walker *walker)
{
    size_t lines = tb_array_length(walker->line_starts);
    walker->comment_lines = TB_ARRAY_CREATE(NULL, size_t);
    tb_array_resize(walker->comment_lines, lines + 1);
    size_t *comments = TB_ARRAY_DATA(walker->comment_lines, size_t);
    for (size_t line = 0; line <= lines; line++)
    {
        comments[line] = TB_DOC_NO_TOKEN;
    }
    const size_t *starts = TB_ARRAY_DATA(walker->line_starts, size_t);
    for (size_t at = 0; at < walker->count; at++)
    {
        const tb_doc_token *token = tb_doc_token_at(walker, at);
        if (token->kind != MRB_TOKEN_COMMENT)
        {
            continue;
        }
        uint32_t line = tb_doc_line_of(walker, token->begin);
        size_t start = starts[line - 1];
        bool alone = true;
        for (size_t offset = start; offset < token->begin; offset++)
        {
            if (!tb_doc_is_blank(walker->text[offset]))
            {
                alone = false;
                break;
            }
        }
        if (alone)
        {
            comments[line] = at;
        }
    }
}

/* The text of a comment after its `#`. */
static void tb_doc_comment_content(const tb_doc_walker *walker, size_t position, size_t *begin,
                                   size_t *end)
{
    const tb_doc_token *token = tb_doc_token_at(walker, position);
    size_t first = token->begin + 1;
    size_t last = token->end;
    while (last > first && tb_doc_is_blank(walker->text[last - 1]))
    {
        last--;
    }
    *begin = first;
    *end = last;
}

/* A comment that is a directive to Ruby or the shell, not a doc: a shebang,
 * or a magic comment such as `# frozen_string_literal: true`. */
static bool tb_doc_is_directive(const tb_doc_walker *walker, size_t position)
{
    static const char *const directives[] = {
        "frozen_string_literal:",    "encoding:", "coding:", "-*-", "warn_indent:",
        "shareable_constant_value:",
    };
    size_t begin = 0;
    size_t end = 0;
    tb_doc_comment_content(walker, position, &begin, &end);
    if (begin < end && walker->text[begin] == '!')
    {
        return true;
    }
    while (begin < end && tb_doc_is_blank(walker->text[begin]))
    {
        begin++;
    }
    for (size_t index = 0; index < sizeof(directives) / sizeof(directives[0]); index++)
    {
        size_t length = tb_str_length(directives[index]);
        if (end - begin >= length && memcmp(walker->text + begin, directives[index], length) == 0)
        {
            return true;
        }
    }
    return false;
}

/* The doc comment of a declaration on line: the comments alone on the lines
 * directly above it, without their `#` and one space; "" without any. */
static char *tb_doc_comment_above(const tb_doc_walker *walker, uint32_t line)
{
    const size_t *comments = TB_ARRAY_DATA(walker->comment_lines, size_t);
    size_t first = line;
    while (first > 1 && comments[first - 1] != TB_DOC_NO_TOKEN &&
           !tb_doc_is_directive(walker, comments[first - 1]))
    {
        first--;
    }
    tb_array *text = TB_ARRAY_CREATE(NULL, char);
    for (size_t at = first; at < line; at++)
    {
        size_t begin = 0;
        size_t end = 0;
        tb_doc_comment_content(walker, comments[at], &begin, &end);
        if (begin < end && walker->text[begin] == ' ')
        {
            begin++;
        }
        if (tb_array_length(text) > 0 || begin < end)
        {
            if (at > first && tb_array_length(text) > 0)
            {
                char newline = '\n';
                tb_array_push(text, &newline);
            }
            tb_array_append(text, walker->text + begin, end - begin);
        }
    }
    /* Blank lines at the end of the comment are not part of its text. */
    while (tb_array_length(text) > 0 && *TB_ARRAY_AT(text, char, tb_array_length(text) - 1) == '\n')
    {
        tb_array_pop(text, NULL);
    }
    return tb_doc_finish(text);
}

/* ---------------------------------------------------------------------------
 * Frames.
 * ------------------------------------------------------------------------- */

static tb_doc_frame *tb_doc_top(const tb_doc_walker *walker)
{
    return TB_ARRAY_AT(walker->frames, tb_doc_frame, tb_array_length(walker->frames) - 1);
}

static void tb_doc_push(tb_doc_walker *walker, tb_doc_frame_kind kind, tb_doc_entry *entry)
{
    tb_doc_frame frame = TB_ZERO;
    frame.kind = kind;
    frame.entry = entry;
    frame.access = TB_DOC_PUBLIC;
    frame.depth = walker->depth;
    tb_array_push(walker->frames, &frame);
}

/* Pushes a frame whose `end` ends the declaration of `closes` on `line`. */
static void tb_doc_push_closing(tb_doc_walker *walker, tb_doc_frame_kind kind, tb_doc_entry *entry,
                                tb_doc_entry *closes, uint32_t line)
{
    tb_doc_push(walker, kind, entry);
    tb_doc_frame *frame = tb_doc_top(walker);
    frame->closes = closes;
    frame->closes_line = line;
}

/* Pops the frame that the `end` at position ends. */
static void tb_doc_pop(tb_doc_walker *walker, size_t position)
{
    if (tb_array_length(walker->frames) <= 1)
    {
        return;
    }
    tb_doc_frame frame = TB_ZERO;
    tb_array_pop(walker->frames, &frame);
    if (frame.closes != NULL)
    {
        uint32_t end_line = tb_doc_line_of(walker, tb_doc_token_at(walker, position)->begin);
        tb_doc_index_close(frame.closes, walker->file, frame.closes_line, end_line);
    }
}

/* The line on which the statement that holds position ends. */
static uint32_t tb_doc_last_line(const tb_doc_walker *walker, size_t position)
{
    size_t end = tb_doc_statement_end(walker, position);
    size_t last = end > position ? end - 1 : position;
    while (last > position && tb_doc_is_comment(walker->tokens[last].kind))
    {
        last--;
    }
    const tb_doc_token *token = tb_doc_token_at(walker, last);
    size_t offset = token->end > token->begin ? token->end - 1 : token->begin;
    return tb_doc_line_of(walker, offset);
}

/* ---------------------------------------------------------------------------
 * Declarations.
 * ------------------------------------------------------------------------- */

/* A constant's path as written after module or class, from position:
 * `Name`, `A::B`, `::Name`. Returns the position after it, and sets path;
 * position itself when there is none. */
static size_t tb_doc_read_constant_path(const tb_doc_walker *walker, size_t position, char **path)
{
    tb_array *text = TB_ARRAY_CREATE(NULL, char);
    size_t at = position;
    if (tb_doc_kind_at(walker, at) == MRB_TOKEN_COLON3)
    {
        tb_array_append(text, "::", 2);
        at = tb_doc_next(walker, at);
    }
    while (tb_doc_kind_at(walker, at) == MRB_TOKEN_CONSTANT)
    {
        const tb_doc_token *token = tb_doc_token_at(walker, at);
        tb_array_append(text, walker->text + token->begin, token->end - token->begin);
        size_t after = tb_doc_next(walker, at);
        at = after;
        if (tb_doc_kind_at(walker, after) != MRB_TOKEN_COLON2)
        {
            break;
        }
        tb_array_append(text, "::", 2);
        at = tb_doc_next(walker, after);
    }
    *path = tb_doc_finish(text);
    if (tb_str_length(*path) == 0 || tb_str_ends_with(*path, "::"))
    {
        tb_str_free(NULL, *path);
        *path = NULL;
        return position;
    }
    return at;
}

/* The full path of a module or class written as `written` in the frame. */
static char *tb_doc_full_path(const tb_doc_frame *frame, const char *written)
{
    if (tb_str_starts_with(written, "::"))
    {
        return tb_str_dup(NULL, written + 2);
    }
    if (frame->entry == NULL)
    {
        return tb_str_dup(NULL, written);
    }
    return tb_fmt_string(NULL, "%s::%s", frame->entry->path, written);
}

/* Declares a module or class at its full path: its namespaces first. */
static tb_doc_entry *tb_doc_declare_namespace(tb_doc_walker *walker, tb_doc_kind kind,
                                              const char *path, const char *superclass,
                                              uint32_t line)
{
    size_t length = tb_str_length(path);
    size_t split = tb_str_rfind(path, 0, length, "::");
    tb_doc_entry *parent = NULL;
    const char *name = path;
    if (split != TB_STR_NOT_FOUND)
    {
        char *parent_path = tb_str_sub(NULL, path, 0, split);
        parent = tb_doc_index_namespace(walker->index, parent_path, walker->file, line,
                                        walker->internal);
        tb_str_free(NULL, parent_path);
        name = path + split + 2;
    }
    char *doc = tb_doc_comment_above(walker, line);
    char *text = NULL;
    if (superclass[0] != '\0')
    {
        text = tb_fmt_string(NULL, "class %s < %s", path, superclass);
    }
    else
    {
        text = tb_fmt_string(NULL, "%s %s", kind == TB_DOC_CLASS ? "class" : "module", path);
    }
    tb_doc_declaration declaration = TB_ZERO;
    declaration.kind = kind;
    declaration.name = name;
    declaration.parent = parent;
    declaration.declaration = text;
    declaration.superclass = superclass;
    declaration.doc = doc;
    declaration.file = walker->file;
    declaration.line = line;
    declaration.internal = walker->internal;
    tb_doc_entry *entry = tb_doc_index_declare(walker->index, &declaration);
    tb_str_free(NULL, text);
    tb_str_free(NULL, doc);
    return entry;
}

static void tb_doc_on_module_or_class(tb_doc_walker *walker, size_t position, bool declaring)
{
    const tb_doc_frame *frame = tb_doc_top(walker);
    bool is_class = tb_doc_kind_at(walker, position) == MRB_TOKEN_CLASS;
    size_t after = tb_doc_next(walker, position);
    if (is_class && tb_doc_kind_at(walker, after) == MRB_TOKEN_LSHFT)
    {
        /* class << self: the defs inside are the enclosing class's own. */
        bool singleton = declaring && frame->kind == TB_DOC_FRAME_NAMESPACE &&
                         tb_doc_text_is(walker, tb_doc_next(walker, after), "self");
        tb_doc_push(walker, singleton ? TB_DOC_FRAME_SINGLETON : TB_DOC_FRAME_OTHER,
                    singleton ? frame->entry : NULL);
        return;
    }
    bool can_declare =
        declaring && (frame->kind == TB_DOC_FRAME_TOP || frame->kind == TB_DOC_FRAME_NAMESPACE);
    char *written = NULL;
    size_t end = tb_doc_read_constant_path(walker, after, &written);
    if (!can_declare || written == NULL)
    {
        tb_str_free(NULL, written);
        tb_doc_push(walker, TB_DOC_FRAME_OTHER, NULL);
        return;
    }
    char *superclass = tb_str_dup(NULL, "");
    if (is_class && tb_doc_kind_at(walker, end) == '<')
    {
        size_t first = tb_doc_next(walker, end);
        tb_str_free(NULL, superclass);
        superclass = tb_doc_span(walker, first, tb_doc_statement_end(walker, first));
    }
    char *path = tb_doc_full_path(frame, written);
    uint32_t line = tb_doc_line_of(walker, tb_doc_token_at(walker, position)->begin);
    tb_doc_entry *entry = tb_doc_declare_namespace(walker, is_class ? TB_DOC_CLASS : TB_DOC_MODULE,
                                                   path, superclass, line);
    tb_str_free(NULL, path);
    tb_str_free(NULL, superclass);
    tb_str_free(NULL, written);
    tb_doc_push_closing(walker, TB_DOC_FRAME_NAMESPACE, entry, entry, line);
}

static void tb_doc_on_def(tb_doc_walker *walker, size_t position, bool declaring)
{
    const tb_doc_frame frame = *tb_doc_top(walker);
    tb_doc_access access = frame.access;
    uint32_t line = tb_doc_line_of(walker, tb_doc_token_at(walker, position)->begin);
    if (position == walker->modified_def)
    {
        declaring = true;
        access = walker->modified_access;
        line = walker->modified_line;
    }
    size_t name = tb_doc_next(walker, position);
    char *receiver = NULL;
    size_t dot = tb_doc_next(walker, name);
    bool has_receiver = (tb_doc_text_is(walker, name, "self") ||
                         tb_doc_kind_at(walker, name) == MRB_TOKEN_CONSTANT) &&
                        tb_doc_kind_at(walker, dot) == '.';
    if (has_receiver)
    {
        receiver = tb_doc_token_text(walker, name);
        name = tb_doc_next(walker, dot);
    }
    if (name >= walker->count)
    {
        tb_str_free(NULL, receiver);
        return;
    }
    size_t after = tb_doc_next(walker, name);
    char *parameters = NULL;
    if (tb_doc_opens_parenthesis(tb_doc_kind_at(walker, after)))
    {
        size_t close = tb_doc_matching_close(walker, after);
        parameters = tb_doc_span(walker, after, close + 1);
        after = tb_doc_next(walker, close);
    }
    else if (tb_doc_ends_statement(tb_doc_kind_at(walker, after)) ||
             tb_doc_kind_at(walker, after) == '=')
    {
        parameters = tb_str_dup(NULL, "");
    }
    else
    {
        size_t end = tb_doc_statement_end(walker, after);
        char *bare = tb_doc_span(walker, after, end);
        parameters = tb_fmt_string(NULL, "(%s)", bare);
        tb_str_free(NULL, bare);
        after = end;
    }
    /* `def name = value` has no end. */
    bool endless = tb_doc_kind_at(walker, after) == '=';
    bool can_declare = declaring && frame.kind != TB_DOC_FRAME_OTHER;
    tb_doc_entry *declared = NULL;
    if (can_declare)
    {
        bool class_method = has_receiver || frame.kind == TB_DOC_FRAME_SINGLETON;
        char *method = tb_doc_token_text(walker, name);
        char *text = tb_fmt_string(NULL, "def %s%s%s%s", class_method ? "self" : "",
                                   class_method ? "." : "", method, parameters);
        char *doc = tb_doc_comment_above(walker, line);
        tb_doc_declaration declaration = TB_ZERO;
        declaration.kind = class_method ? TB_DOC_CLASS_METHOD : TB_DOC_INSTANCE_METHOD;
        declaration.name = method;
        declaration.parent = frame.entry;
        declaration.declaration = text;
        declaration.parameters = parameters;
        declaration.doc = doc;
        declaration.file = walker->file;
        declaration.line = line;
        declaration.access = access;
        declaration.internal = walker->internal;
        if (endless)
        {
            declaration.end_line = tb_doc_last_line(walker, after);
        }
        declared = tb_doc_index_declare(walker->index, &declaration);
        tb_str_free(NULL, doc);
        tb_str_free(NULL, text);
        tb_str_free(NULL, method);
    }
    tb_str_free(NULL, parameters);
    tb_str_free(NULL, receiver);
    if (!endless)
    {
        tb_doc_push_closing(walker, TB_DOC_FRAME_OTHER, NULL, declared, line);
    }
}

static void tb_doc_on_constant(tb_doc_walker *walker, size_t position)
{
    const tb_doc_frame *frame = tb_doc_top(walker);
    size_t equals = tb_doc_next(walker, position);
    if (tb_doc_kind_at(walker, equals) != '=')
    {
        return;
    }
    size_t first = tb_doc_next(walker, equals);
    tb_array *value = TB_ARRAY_CREATE(NULL, char);
    tb_doc_append_span(walker, first, tb_doc_statement_end(walker, first), value);
    tb_doc_cut(value);
    char *value_text = tb_doc_finish(value);
    char *name = tb_doc_token_text(walker, position);
    char *text = tb_fmt_string(NULL, "%s = %s", name, value_text);
    uint32_t line = tb_doc_line_of(walker, tb_doc_token_at(walker, position)->begin);
    char *doc = tb_doc_comment_above(walker, line);
    tb_doc_declaration declaration = TB_ZERO;
    declaration.kind = TB_DOC_CONSTANT;
    declaration.name = name;
    declaration.parent = frame->entry;
    declaration.declaration = text;
    declaration.doc = doc;
    declaration.file = walker->file;
    declaration.line = line;
    declaration.end_line = tb_doc_last_line(walker, position);
    declaration.internal = walker->internal;
    (void)tb_doc_index_declare(walker->index, &declaration);
    tb_str_free(NULL, doc);
    tb_str_free(NULL, text);
    tb_str_free(NULL, name);
    tb_str_free(NULL, value_text);
}

/* One argument of a call: the tokens [first, last). */
typedef struct tb_doc_argument
{
    size_t first;
    size_t last;
} tb_doc_argument;

/* The arguments of the call whose name is at position, split at the commas
 * outside brackets, into arguments (tb_doc_argument). */
static void tb_doc_read_arguments(const tb_doc_walker *walker, size_t position, tb_array *arguments)
{
    size_t open = tb_doc_next(walker, position);
    bool parenthesized = tb_doc_opens_parenthesis(tb_doc_kind_at(walker, open)) &&
                         open < walker->count &&
                         walker->tokens[open].begin == walker->tokens[position].end;
    /* Inside the parentheses, or to the end of the statement without them. */
    size_t first = parenthesized ? tb_doc_next(walker, open) : open;
    size_t last =
        parenthesized ? tb_doc_matching_close(walker, open) : tb_doc_statement_end(walker, open);
    size_t depth = 0;
    size_t start = first;
    for (size_t at = first; at < last; at++)
    {
        int kind = walker->tokens[at].kind;
        if (tb_doc_opens_bracket(kind))
        {
            depth++;
        }
        else if (tb_doc_closes_bracket(kind) && depth > 0)
        {
            depth--;
        }
        else if (kind == ',' && depth == 0)
        {
            tb_doc_argument argument = {start, at};
            tb_array_push(arguments, &argument);
            start = tb_doc_next(walker, at);
        }
    }
    if (start < last)
    {
        tb_doc_argument argument = {start, last};
        tb_array_push(arguments, &argument);
    }
}

/* The name of a symbol argument, `:name`; NULL for any other argument. */
static char *tb_doc_symbol_of(const tb_doc_walker *walker, tb_doc_argument argument)
{
    size_t name = tb_doc_next(walker, argument.first);
    bool symbol = tb_doc_kind_at(walker, argument.first) == MRB_TOKEN_SYMBEG &&
                  name < argument.last && tb_doc_next(walker, name) >= argument.last &&
                  !tb_doc_is_comment(tb_doc_kind_at(walker, name));
    if (!symbol)
    {
        return NULL;
    }
    return tb_doc_token_text(walker, name);
}

/* Whether an argument is the label `label:` and a value; sets the value's
 * first token. */
static bool tb_doc_is_labelled(const tb_doc_walker *walker, tb_doc_argument argument,
                               const char *label, size_t *value)
{
    size_t tag = tb_doc_next(walker, argument.first);
    if (!tb_doc_text_is(walker, argument.first, label) ||
        tb_doc_kind_at(walker, tag) != MRB_TOKEN_LABEL_TAG)
    {
        return false;
    }
    *value = tb_doc_next(walker, tag);
    return true;
}

/* The text a string literal of tokens [first, last) holds, its escapes of
 * quotes, backslashes and line breaks read; its source, when it is not one
 * plain string. */
static char *tb_doc_string_value(const tb_doc_walker *walker, size_t first, size_t last)
{
    size_t end_token = tb_doc_next(walker, first);
    bool plain = tb_doc_kind_at(walker, first) == MRB_TOKEN_STRING_BEG && end_token < last &&
                 tb_doc_kind_at(walker, end_token) == MRB_TOKEN_STRING &&
                 tb_doc_next(walker, end_token) >= last;
    if (!plain)
    {
        return tb_doc_span(walker, first, last);
    }
    const tb_doc_token *opening = tb_doc_token_at(walker, first);
    const tb_doc_token *closing = tb_doc_token_at(walker, end_token);
    char quote = walker->text[opening->begin];
    size_t begin = opening->end;
    size_t end = closing->end > begin ? closing->end - 1 : begin;
    tb_array *text = TB_ARRAY_CREATE(NULL, char);
    for (size_t offset = begin; offset < end; offset++)
    {
        char character = walker->text[offset];
        if (character == '\\' && offset + 1 < end)
        {
            char escaped = walker->text[offset + 1];
            bool read = escaped == '\\' || escaped == quote || (quote == '"' && escaped == 'n');
            if (read)
            {
                character = escaped == 'n' ? '\n' : escaped;
                offset++;
            }
        }
        tb_array_push(text, &character);
    }
    return tb_doc_finish(text);
}

static void tb_doc_declare_member(tb_doc_walker *walker, size_t position, tb_doc_kind kind,
                                  const char *name, const char *text, const char *type,
                                  const char *doc, uint32_t line)
{
    tb_doc_declaration declaration = TB_ZERO;
    declaration.kind = kind;
    declaration.name = name;
    declaration.parent = tb_doc_top(walker)->entry;
    declaration.declaration = text;
    declaration.type = type;
    declaration.doc = doc;
    declaration.file = walker->file;
    declaration.line = line;
    declaration.end_line = tb_doc_last_line(walker, position);
    declaration.internal = walker->internal;
    (void)tb_doc_index_declare(walker->index, &declaration);
}

/* property(:name, :type, default: value, doc: "...") */
static void tb_doc_on_property(tb_doc_walker *walker, size_t position, uint32_t line,
                               const tb_array *arguments)
{
    size_t count = tb_array_length(arguments);
    const tb_doc_argument *list = TB_ARRAY_DATA(arguments, tb_doc_argument);
    char *name = count > 0 ? tb_doc_symbol_of(walker, list[0]) : NULL;
    if (name == NULL)
    {
        return;
    }
    char *type = count > 1 ? tb_doc_symbol_of(walker, list[1]) : NULL;
    char *doc_argument = NULL;
    tb_array *text = TB_ARRAY_CREATE(NULL, char);
    char *call = tb_doc_token_text(walker, position);
    tb_array_append(text, call, tb_str_length(call));
    tb_array_append(text, "(", 1);
    bool any = false;
    for (size_t index = 0; index < count; index++)
    {
        size_t value = 0;
        if (doc_argument == NULL && tb_doc_is_labelled(walker, list[index], "doc", &value))
        {
            doc_argument = tb_doc_string_value(walker, value, list[index].last);
            continue;
        }
        if (any)
        {
            tb_array_append(text, ", ", 2);
        }
        tb_doc_append_span(walker, list[index].first, list[index].last, text);
        any = true;
    }
    tb_array_append(text, ")", 1);
    char *declaration = tb_doc_finish(text);
    char *comment = tb_doc_comment_above(walker, line);
    char *doc = NULL;
    if (doc_argument != NULL && comment[0] != '\0')
    {
        doc = tb_fmt_string(NULL, "%s\n\n%s", doc_argument, comment);
    }
    else
    {
        doc = tb_str_dup(NULL, doc_argument != NULL ? doc_argument : comment);
    }
    tb_doc_declare_member(walker, position, TB_DOC_PROPERTY, name, declaration, type, doc, line);
    tb_str_free(NULL, doc);
    tb_str_free(NULL, comment);
    tb_str_free(NULL, declaration);
    tb_str_free(NULL, call);
    tb_str_free(NULL, doc_argument);
    tb_str_free(NULL, type);
    tb_str_free(NULL, name);
}

/* signal(:a, :b) and attr_reader(:a, :b): one entry for each name. */
static void tb_doc_on_names(tb_doc_walker *walker, size_t position, uint32_t line,
                            const tb_array *arguments, tb_doc_kind kind)
{
    char *call = tb_doc_token_text(walker, position);
    char *doc = tb_doc_comment_above(walker, line);
    size_t count = tb_array_length(arguments);
    const tb_doc_argument *list = TB_ARRAY_DATA(arguments, tb_doc_argument);
    for (size_t index = 0; index < count; index++)
    {
        char *name = tb_doc_symbol_of(walker, list[index]);
        if (name == NULL)
        {
            continue;
        }
        char *text = tb_fmt_string(NULL, "%s(:%s)", call, name);
        tb_doc_declare_member(walker, position, kind, name, text, NULL, doc, line);
        tb_str_free(NULL, text);
        tb_str_free(NULL, name);
    }
    tb_str_free(NULL, doc);
    tb_str_free(NULL, call);
}

/* private(:a, :b) and its kin: each name's access, set after the file. */
static void tb_doc_on_access_names(tb_doc_walker *walker, const tb_array *arguments,
                                   tb_doc_kind kind, tb_doc_access access)
{
    size_t count = tb_array_length(arguments);
    const tb_doc_argument *list = TB_ARRAY_DATA(arguments, tb_doc_argument);
    for (size_t index = 0; index < count; index++)
    {
        char *name = tb_doc_symbol_of(walker, list[index]);
        if (name == NULL)
        {
            continue;
        }
        tb_doc_access_change change = {0};
        change.parent = tb_doc_top(walker)->entry;
        change.kind = kind;
        change.name = name;
        change.access = access;
        tb_array_push(walker->changes, &change);
    }
}

static bool tb_doc_access_named(const tb_doc_walker *walker, size_t position, tb_doc_access *access)
{
    if (tb_doc_text_is(walker, position, "public"))
    {
        *access = TB_DOC_PUBLIC;
        return true;
    }
    if (tb_doc_text_is(walker, position, "protected"))
    {
        *access = TB_DOC_PROTECTED;
        return true;
    }
    if (tb_doc_text_is(walker, position, "private"))
    {
        *access = TB_DOC_PRIVATE;
        return true;
    }
    return false;
}

/* private, protected and public: alone, for the defs after them; before a
 * def, for it; with names, for those. */
static void tb_doc_on_access(tb_doc_walker *walker, size_t position, uint32_t line,
                             tb_doc_access access)
{
    tb_doc_frame *frame = tb_doc_top(walker);
    size_t next = tb_doc_next(walker, position);
    int kind = tb_doc_kind_at(walker, next);
    if (tb_doc_ends_statement(kind))
    {
        frame->access = access;
        return;
    }
    if (kind == MRB_TOKEN_DEF)
    {
        walker->modified_def = next;
        walker->modified_access = access;
        walker->modified_line = line;
        return;
    }
    tb_array *arguments = TB_ARRAY_CREATE(NULL, tb_doc_argument);
    tb_doc_read_arguments(walker, position, arguments);
    tb_doc_kind method =
        frame->kind == TB_DOC_FRAME_SINGLETON ? TB_DOC_CLASS_METHOD : TB_DOC_INSTANCE_METHOD;
    tb_doc_on_access_names(walker, arguments, method, access);
    tb_array_destroy(arguments);
}

static void tb_doc_on_identifier(tb_doc_walker *walker, size_t position)
{
    tb_doc_frame *frame = tb_doc_top(walker);
    uint32_t line = tb_doc_line_of(walker, tb_doc_token_at(walker, position)->begin);
    tb_doc_access access = TB_DOC_PUBLIC;
    if (tb_doc_access_named(walker, position, &access))
    {
        tb_doc_on_access(walker, position, line, access);
        return;
    }
    if (frame->kind != TB_DOC_FRAME_NAMESPACE)
    {
        return;
    }
    tb_doc_kind kind = TB_DOC_MODULE;
    tb_doc_access set = TB_DOC_PRIVATE;
    bool names = false;
    bool changes_access = false;
    if (tb_doc_text_is(walker, position, "property"))
    {
        kind = TB_DOC_PROPERTY;
    }
    else if (tb_doc_text_is(walker, position, "signal"))
    {
        kind = TB_DOC_SIGNAL;
        names = true;
    }
    else if (tb_doc_text_is(walker, position, "attr_reader") ||
             tb_doc_text_is(walker, position, "attr_writer") ||
             tb_doc_text_is(walker, position, "attr_accessor"))
    {
        kind = TB_DOC_ATTRIBUTE;
        names = true;
    }
    else if (tb_doc_text_is(walker, position, "private_class_method") ||
             tb_doc_text_is(walker, position, "public_class_method"))
    {
        kind = TB_DOC_CLASS_METHOD;
        set = tb_doc_text_is(walker, position, "public_class_method") ? TB_DOC_PUBLIC
                                                                      : TB_DOC_PRIVATE;
        changes_access = true;
    }
    else if (tb_doc_text_is(walker, position, "private_constant") ||
             tb_doc_text_is(walker, position, "public_constant"))
    {
        kind = TB_DOC_CONSTANT;
        set = tb_doc_text_is(walker, position, "public_constant") ? TB_DOC_PUBLIC : TB_DOC_PRIVATE;
        changes_access = true;
    }
    else
    {
        return;
    }
    tb_array *arguments = TB_ARRAY_CREATE(NULL, tb_doc_argument);
    tb_doc_read_arguments(walker, position, arguments);
    if (changes_access)
    {
        tb_doc_on_access_names(walker, arguments, kind, set);
    }
    else if (names)
    {
        tb_doc_on_names(walker, position, line, arguments, kind);
    }
    else
    {
        tb_doc_on_property(walker, position, line, arguments);
    }
    tb_array_destroy(arguments);
}

static void tb_doc_walk_tokens(tb_doc_walker *walker)
{
    bool statement_start = true;
    tb_doc_push(walker, TB_DOC_FRAME_TOP, NULL);
    for (size_t position = 0; position < walker->count; position++)
    {
        int kind = walker->tokens[position].kind;
        if (tb_doc_is_comment(kind))
        {
            continue;
        }
        if (kind == MRB_TOKEN_DATA)
        {
            break;
        }
        bool at_start = statement_start;
        statement_start = false;
        const tb_doc_frame *frame = tb_doc_top(walker);
        bool declaring =
            at_start && frame->kind != TB_DOC_FRAME_OTHER && walker->depth == frame->depth;
        bool in_body = frame->kind == TB_DOC_FRAME_TOP || frame->kind == TB_DOC_FRAME_NAMESPACE;
        if (tb_doc_ends_statement(kind))
        {
            statement_start = true;
        }
        else if (tb_doc_opens_bracket(kind))
        {
            walker->depth++;
        }
        else if (tb_doc_closes_bracket(kind))
        {
            walker->depth = walker->depth > 0 ? walker->depth - 1 : 0;
        }
        else if (kind == MRB_TOKEN_MODULE || kind == MRB_TOKEN_CLASS)
        {
            tb_doc_on_module_or_class(walker, position, declaring);
        }
        else if (kind == MRB_TOKEN_DEF)
        {
            tb_doc_on_def(walker, position, declaring);
        }
        else if (tb_doc_opens_body(kind))
        {
            tb_doc_push(walker, TB_DOC_FRAME_OTHER, NULL);
        }
        else if (kind == MRB_TOKEN_END)
        {
            tb_doc_pop(walker, position);
        }
        else if (kind == MRB_TOKEN_CONSTANT && declaring && in_body)
        {
            tb_doc_on_constant(walker, position);
        }
        else if (kind == MRB_TOKEN_IDENTIFIER && declaring)
        {
            tb_doc_on_identifier(walker, position);
        }
    }
}

static tb_array *tb_doc_find_line_starts(const char *text, size_t length)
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

static bool tb_doc_path_is_internal(const char *file)
{
    return tb_str_starts_with(file, "internal/") ||
           tb_str_find(file, 0, TB_STR_END, "/internal/") != TB_STR_NOT_FOUND;
}

tb_doc_result tb_doc_extract(tb_doc_index *index, const char *file, const char *text, size_t length)
{
    size_t changes = 0;
    tb_doc_result result = TB_DOC_OK;
    tb_doc_walker walker = {0};
    tb_doc_parse_job job = {0};
    walker.index = index;
    walker.file = file;
    walker.internal = tb_doc_path_is_internal(file);
    walker.text = text;
    walker.length = length;
    walker.line_starts = tb_doc_find_line_starts(text, length);
    walker.frames = TB_ARRAY_CREATE(NULL, tb_doc_frame);
    walker.changes = TB_ARRAY_CREATE(NULL, tb_doc_access_change);
    walker.modified_def = TB_DOC_NO_TOKEN;
    job.tokens = TB_ARRAY_CREATE(NULL, tb_doc_token);
    if (tb_array_length(walker.line_starts) > TB_DOC_MAX_LINES)
    {
        result = TB_DOC_TOO_LARGE;
        tb_doc_index_add_problem(index, file, 0,
                                 "the file has more lines than the parser counts, 65535");
        goto cleanup;
    }
    job.name = file;
    job.text = text;
    job.length = length;
    result = tb_doc_parse(&job);
    if (result == TB_DOC_SYNTAX_ERROR)
    {
        tb_doc_index_add_problem(index, file, job.error_line, job.error_message);
        goto cleanup;
    }
    if (result != TB_DOC_OK)
    {
        tb_doc_index_add_problem(index, file, 0, "the parser could not have its memory");
        goto cleanup;
    }
    walker.tokens = TB_ARRAY_DATA(job.tokens, tb_doc_token);
    walker.count = tb_array_length(job.tokens);
    tb_doc_find_comment_lines(&walker);
    tb_doc_walk_tokens(&walker);
    changes = tb_array_length(walker.changes);
    for (size_t position = 0; position < changes; position++)
    {
        const tb_doc_access_change *change =
            TB_ARRAY_AT(walker.changes, tb_doc_access_change, position);
        tb_doc_index_set_access(index, change->parent, change->kind, change->name, change->access);
    }

cleanup:
    for (size_t position = 0; position < tb_array_length(walker.changes); position++)
    {
        tb_str_free(NULL, TB_ARRAY_AT(walker.changes, tb_doc_access_change, position)->name);
    }
    tb_array_destroy(walker.changes);
    tb_array_destroy(walker.frames);
    tb_array_destroy(walker.line_starts);
    tb_array_destroy(walker.comment_lines);
    tb_array_destroy(job.tokens);
    tb_free(job.error_message);
    return result;
}
