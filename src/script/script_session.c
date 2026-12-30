/* Sessions (badger/script.h): entries of Ruby evaluated one after another at
 * the top level of a state, their local variables kept, as a REPL needs; and
 * what a REPL's editor asks without running anything: whether an entry is
 * whole, its tokens, and the names that may come next.
 *
 * The local variables are kept as mruby's own REPL keeps them: one compile
 * context lives as long as the session, so that the parser knows the names
 * the entries before assigned, and each entry runs at the top level with the
 * stack's slots of those names kept. */
#include "badger/script.h"

#include "script_internal.h"

#include "badger/array.h"
#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/sort.h"
#include "badger/str.h"
#include "badger/vfs.h"

#include <mruby.h>
#include <mruby/class.h>
#include <mruby/compile.h>
#include <mruby/error.h>
#include <mruby/internal.h>
#include <mruby/irep.h>
#include <mruby/proc.h>
#include <mruby/string.h>
#include <mruby/variable.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* What the session's entries are called when the caller names them nothing. */
#define TB_SCRIPT_SESSION_NAME "(repl)"

/* The hidden instance variable of the top-level object that holds the last
 * value, which `_` returns: a name without '@' is one no script can write. */
#define TB_SCRIPT_SESSION_LAST "_"

/* What mruby's parser says when a source ends before its grammar does. */
#define TB_SCRIPT_UNEXPECTED_END "syntax error, unexpected end of file"

struct tb_script_session
{
    tb_script *script;
    /* The entries' compile context: their name, the line the next begins
     * on, and the local variables the entries before assigned. */
    mrb_ccontext *context;
    char *name;
    /* Whether an entry has run, so that the next keeps the stack's slots of
     * the local variables. */
    bool ran;
    /* The last value, as tb_script_value gives it; owned. */
    char *inspect;
    size_t inspect_length;
    char *class_name;
};

/* Ruby's keywords, which may begin an entry. */
static const char *const tb_script_keywords[] = {
    "BEGIN",  "END",    "__ENCODING__", "__FILE__", "__LINE__", "alias", "and",   "begin", "break",
    "case",   "class",  "def",          "defined?", "do",       "else",  "elsif", "end",   "ensure",
    "false",  "for",    "if",           "in",       "module",   "next",  "nil",   "not",   "or",
    "redo",   "rescue", "retry",        "return",   "self",     "super", "then",  "true",  "undef",
    "unless", "until",  "when",         "while",    "yield"};

/* ---------------------------------------------------------------------------
 * Making and destroying.
 * ------------------------------------------------------------------------- */

/* `_`: the value of the last entry that ran. */
static mrb_value tb_script_session_m_last(mrb_state *mrb, mrb_value self)
{
    return mrb_iv_get(mrb, self, mrb_intern_lit(mrb, TB_SCRIPT_SESSION_LAST));
}

typedef struct tb_script_session_open_job
{
    tb_script_session *session;
} tb_script_session_open_job;

static mrb_value tb_script_session_open(mrb_state *mrb, void *userdata)
{
    tb_script_session_open_job *job = (tb_script_session_open_job *)userdata;
    tb_script_session *session = job->session;
    session->context = mrb_ccontext_new(mrb);
    mrb_ccontext_filename(mrb, session->context, session->name);
    session->context->capture_errors = TRUE;
    session->context->lineno = 1;
    mrb_value top = mrb_top_self(mrb);
    mrb_iv_set(mrb, top, mrb_intern_lit(mrb, TB_SCRIPT_SESSION_LAST), mrb_nil_value());
    mrb_define_singleton_method(mrb, mrb_obj_ptr(top), "_", tb_script_session_m_last,
                                MRB_ARGS_NONE());
    return mrb_nil_value();
}

tb_script_result tb_script_session_create(tb_script *script, const char *name,
                                          tb_script_session **session)
{
    TB_ASSERT(script != NULL && session != NULL);
    *session = NULL;
    tb_script_clear_error(script);
    if (script->session != NULL)
    {
        return tb_script_fail(script, TB_SCRIPT_IN_USE, "",
                              "the state has a session already: destroy it first", "", 0, "");
    }
    tb_script_session *made = (tb_script_session *)tb_calloc(1, sizeof(*made));
    made->script = script;
    made->name = tb_str_dup(NULL, name == NULL ? TB_SCRIPT_SESSION_NAME : name);
    mrb_state *mrb = script->mrb;
    int arena = mrb_gc_arena_save(mrb);
    tb_script_session_open_job job = {made};
    mrb_bool raised = FALSE;
    (void)mrb_protect_error(mrb, tb_script_session_open, &job, &raised);
    mrb->exc = NULL;
    mrb_gc_arena_restore(mrb, arena);
    if (raised)
    {
        if (made->context != NULL)
        {
            mrb_ccontext_free(mrb, made->context);
        }
        tb_str_free(NULL, made->name);
        tb_free(made);
        return tb_script_fail(script, TB_SCRIPT_NO_MEMORY, "NoMemoryError",
                              "a session could not be opened", "", 0, "");
    }
    script->session = made;
    *session = made;
    return TB_SCRIPT_OK;
}

void tb_script_session_destroy(tb_script_session *session)
{
    if (session == NULL)
    {
        return;
    }
    tb_script *script = session->script;
    mrb_state *mrb = script->mrb;
    mrb_ccontext_free(mrb, session->context);
    mrb_iv_set(mrb, mrb_top_self(mrb), mrb_intern_lit(mrb, TB_SCRIPT_SESSION_LAST),
               mrb_nil_value());
    script->session = NULL;
    tb_str_free(NULL, session->name);
    tb_free(session->inspect);
    tb_str_free(NULL, session->class_name);
    tb_free(session);
}

tb_script *tb_script_session_script(const tb_script_session *session)
{
    TB_ASSERT(session != NULL);
    return session->script;
}

/* ---------------------------------------------------------------------------
 * Reading without running: whether an entry is whole, and its tokens.
 * ------------------------------------------------------------------------- */

/* One parse that runs nothing, in a compile context of its own that knows
 * the session's local variables, so that the session's is not changed. */
typedef struct tb_script_session_read_job
{
    tb_script_session *session;
    const char *source;
    size_t length;
    mrb_ccontext *context;
    struct mrb_parser_state *parser;
    /* Where tokens go, when they are asked for: struct mrb_parser_token. */
    tb_array *tokens;
    tb_script_entry_status status;
} tb_script_session_read_job;

static void tb_script_session_collect(struct mrb_parser_state *parser,
                                      const struct mrb_parser_token *token, void *data)
{
    (void)parser;
    tb_array_push((tb_array *)data, token);
}

/* Whether a source ends in a backslash, which joins its line to the next. */
static bool tb_script_ends_joined(const char *source, size_t length)
{
    while (length > 0 && (source[length - 1] == '\n' || source[length - 1] == '\r'))
    {
        length--;
    }
    return length > 0 && source[length - 1] == '\\';
}

/* Whether a parse that ended wants more lines: mruby's own REPL's reading of
 * where its parser stopped. */
static tb_script_entry_status tb_script_session_status(const struct mrb_parser_state *parser,
                                                       const char *source, size_t length)
{
    if (parser->parsing_heredoc != NULL || parser->lex_strterm != NULL)
    {
        return TB_SCRIPT_ENTRY_INCOMPLETE;
    }
    if (parser->nerr > 0)
    {
        const char *message = parser->error_buffer[0].message;
        if ((message != NULL && tb_str_starts_with(message, TB_SCRIPT_UNEXPECTED_END)) ||
            tb_script_ends_joined(source, length))
        {
            return TB_SCRIPT_ENTRY_INCOMPLETE;
        }
        return TB_SCRIPT_ENTRY_INVALID;
    }
    /* After a '.', a method's name comes next; after `class`, its name;
     * after `def`, a method's name; after `if` and its kin, a condition. */
    const enum mrb_lex_state_enum state = parser->lstate;
    if (state == EXPR_DOT || state == EXPR_CLASS || state == EXPR_FNAME || state == EXPR_VALUE)
    {
        return TB_SCRIPT_ENTRY_INCOMPLETE;
    }
    return TB_SCRIPT_ENTRY_COMPLETE;
}

static mrb_value tb_script_session_read(mrb_state *mrb, void *userdata)
{
    tb_script_session_read_job *job = (tb_script_session_read_job *)userdata;
    const mrb_ccontext *own = job->session->context;
    job->context = mrb_ccontext_new(mrb);
    job->context->capture_errors = TRUE;
    job->context->no_exec = TRUE;
    if (own->slen > 0)
    {
        job->context->syms = (mrb_sym *)mrb_calloc(mrb, (size_t)own->slen, sizeof(mrb_sym));
        memcpy(job->context->syms, own->syms, (size_t)own->slen * sizeof(mrb_sym));
        job->context->slen = own->slen;
    }
    job->parser = mrb_parser_new(mrb);
    if (job->parser == NULL)
    {
        mrb_raise_nomemory(mrb);
    }
    job->parser->s = job->source;
    job->parser->send = job->source + job->length;
    if (job->tokens != NULL)
    {
        mrb_parser_set_token_hook(job->parser, tb_script_session_collect, job->tokens);
    }
    mrb_parser_parse(job->parser, job->context);
    job->status = tb_script_session_status(job->parser, job->source, job->length);
    return mrb_nil_value();
}

/* Parses a source as the job says. false when memory ran out. */
static bool tb_script_session_parse(tb_script_session_read_job *job)
{
    mrb_state *mrb = job->session->script->mrb;
    int arena = mrb_gc_arena_save(mrb);
    mrb_bool raised = FALSE;
    (void)mrb_protect_error(mrb, tb_script_session_read, job, &raised);
    mrb->exc = NULL;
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
    mrb_gc_arena_restore(mrb, arena);
    return !raised;
}

tb_script_entry_status tb_script_session_check(tb_script_session *session, const char *source,
                                               size_t length)
{
    TB_ASSERT(session != NULL && (source != NULL || length == 0));
    tb_script_session_read_job job = {0};
    job.session = session;
    job.source = source == NULL ? "" : source;
    job.length = length;
    if (!tb_script_session_parse(&job))
    {
        return TB_SCRIPT_ENTRY_COMPLETE;
    }
    return job.status;
}

static bool tb_script_is_keyword_token(int kind)
{
    return kind >= MRB_TOKEN_CLASS && kind <= MRB_TOKEN_ENCODING;
}

static bool tb_script_is_string_token(int kind)
{
    switch (kind)
    {
    case MRB_TOKEN_CHAR:
    case MRB_TOKEN_XSTRING:
    case MRB_TOKEN_STRING:
    case MRB_TOKEN_STRING_PART:
    case MRB_TOKEN_STRING_MID:
    case MRB_TOKEN_STRING_BEG:
    case MRB_TOKEN_XSTRING_BEG:
    case MRB_TOKEN_STRING_DVAR:
    case MRB_TOKEN_WORDS_BEG:
    case MRB_TOKEN_SYMBOLS_BEG:
    case MRB_TOKEN_HEREDOC_BEG:
    case MRB_TOKEN_HEREDOC_END:
    case MRB_TOKEN_LITERAL_DELIM:
    case MRB_TOKEN_HD_LITERAL_DELIM:
    case MRB_TOKEN_HD_STRING_PART:
    case MRB_TOKEN_HD_STRING_MID:
    case MRB_TOKEN_HD_STRING_DVAR:
        return true;
    default:
        return false;
    }
}

/* What a token is, alone; a symbol's name and a label's are made symbols
 * by the tokens around them. */
static tb_script_token_kind tb_script_token_kind_of(const struct mrb_parser_token *token,
                                                    bool in_regexp)
{
    const int kind = token->kind;
    if (tb_script_is_keyword_token(kind))
    {
        /* After def, alias and their kin, a keyword is a method's name. */
        return token->state_before == EXPR_FNAME ? TB_SCRIPT_TOKEN_OTHER : TB_SCRIPT_TOKEN_KEYWORD;
    }
    if (tb_script_is_string_token(kind))
    {
        return in_regexp ? TB_SCRIPT_TOKEN_REGEXP : TB_SCRIPT_TOKEN_STRING;
    }
    switch (kind)
    {
    case MRB_TOKEN_CONSTANT:
        return TB_SCRIPT_TOKEN_CONSTANT;
    case MRB_TOKEN_INTEGER:
    case MRB_TOKEN_FLOAT:
    case MRB_TOKEN_UMINUS_NUM:
        return TB_SCRIPT_TOKEN_NUMBER;
    case MRB_TOKEN_GVAR:
    case MRB_TOKEN_IVAR:
    case MRB_TOKEN_CVAR:
    case MRB_TOKEN_NTH_REF:
    case MRB_TOKEN_BACK_REF:
        return TB_SCRIPT_TOKEN_VARIABLE;
    case MRB_TOKEN_REGEXP_BEG:
    case MRB_TOKEN_REGEXP:
        return TB_SCRIPT_TOKEN_REGEXP;
    case MRB_TOKEN_SYMBEG:
    case MRB_TOKEN_LABEL_TAG:
        return TB_SCRIPT_TOKEN_SYMBOL;
    case MRB_TOKEN_COMMENT:
    case MRB_TOKEN_EMBEDDED_DOCUMENT:
    case MRB_TOKEN_DATA:
        return TB_SCRIPT_TOKEN_COMMENT;
    default:
        return TB_SCRIPT_TOKEN_OTHER;
    }
}

/* The lexer reports a comment it reads ahead of a newline before the
 * newline: put them in the order of the source. */
static int tb_script_token_compare(const void *left, const void *right, void *context)
{
    (void)context;
    const struct mrb_parser_token *a = (const struct mrb_parser_token *)left;
    const struct mrb_parser_token *b = (const struct mrb_parser_token *)right;
    if (a->begin != b->begin)
    {
        return a->begin < b->begin ? -1 : 1;
    }
    return 0;
}

size_t tb_script_session_tokens(tb_script_session *session, const char *source, size_t length,
                                tb_script_token *tokens, size_t capacity)
{
    TB_ASSERT(session != NULL && (source != NULL || length == 0));
    TB_ASSERT(tokens != NULL || capacity == 0);
    tb_script_session_read_job job = {0};
    job.session = session;
    job.source = source == NULL ? "" : source;
    job.length = length;
    job.tokens = TB_ARRAY_CREATE(NULL, struct mrb_parser_token);
    (void)tb_script_session_parse(&job);
    struct mrb_parser_token *read = TB_ARRAY_DATA(job.tokens, struct mrb_parser_token);
    const size_t count = tb_array_length(job.tokens);
    tb_sort_stable(read, count, sizeof(*read), tb_script_token_compare, NULL, NULL);
    size_t written = 0;
    bool in_regexp = false;
    for (size_t index = 0; index < count; index++)
    {
        const struct mrb_parser_token *token = &read[index];
        /* A newline token, which spans a comment before it, and what the
         * lexer reports with no width, take no color. */
        if (token->kind == '\n' || token->end <= token->begin || token->end > length)
        {
            continue;
        }
        if (token->kind == MRB_TOKEN_REGEXP_BEG)
        {
            in_regexp = true;
        }
        tb_script_token_kind kind = tb_script_token_kind_of(token, in_regexp);
        if (token->kind == MRB_TOKEN_REGEXP)
        {
            in_regexp = false;
        }
        const bool after_colon = index > 0 && read[index - 1].kind == MRB_TOKEN_SYMBEG &&
                                 read[index - 1].end == token->begin;
        const bool before_label = index + 1 < count &&
                                  read[index + 1].kind == MRB_TOKEN_LABEL_TAG &&
                                  read[index + 1].begin == token->end;
        if ((after_colon && !tb_script_is_string_token(token->kind)) || before_label)
        {
            kind = TB_SCRIPT_TOKEN_SYMBOL;
        }
        if (written < capacity)
        {
            tokens[written] = TB_LITERAL(tb_script_token){token->begin, token->end, kind};
        }
        written++;
    }
    tb_array_destroy(job.tokens);
    return written;
}

/* ---------------------------------------------------------------------------
 * Evaluating.
 * ------------------------------------------------------------------------- */

typedef struct tb_script_session_eval_job
{
    tb_script_session *session;
    const char *source;
    size_t length;
    struct mrb_parser_state *parser;
    bool syntax_error;
    int32_t line;
    char *message;
} tb_script_session_eval_job;

/* Records a syntax error from the job's parser. */
static void tb_script_session_syntax(tb_script_session_eval_job *job, int32_t line,
                                     const char *message)
{
    job->syntax_error = true;
    job->line = line;
    job->message = tb_str_dup(NULL, message == NULL ? "syntax error" : message);
}

/* Parses and runs the job's entry at the top level, its locals kept; the
 * value is left in the hidden `_` of the top-level object, where the
 * collector sees it. Protected by the caller, as tb_script_run_job() is. */
static mrb_value tb_script_session_run(mrb_state *mrb, void *userdata)
{
    tb_script_session_eval_job *job = (tb_script_session_eval_job *)userdata;
    tb_script_session *session = job->session;
    mrb_ccontext *context = session->context;
    /* The slots of the locals assigned before, and not of those this entry
     * adds, which begin as nil. */
    const int known = context->slen;
    const mrb_int keep = session->ran ? (mrb_int)known + 1 : 0;
    job->parser = mrb_parser_new(mrb);
    if (job->parser == NULL)
    {
        mrb_raise_nomemory(mrb);
    }
    job->parser->s = job->source;
    job->parser->send = job->source + job->length;
    mrb_parser_parse(job->parser, context);
    if (job->parser->nerr > 0 || job->parser->tree == NULL)
    {
        const struct mrb_parser_message *first = &job->parser->error_buffer[0];
        tb_script_session_syntax(job, first->lineno, first->message);
        return mrb_nil_value();
    }
    struct RProc *proc = mrb_generate_code(mrb, job->parser);
    if (proc == NULL)
    {
        /* The locals the parse added have no slots: forget them. */
        context->slen = known;
        tb_script_session_syntax(job, (int32_t)context->lineno,
                                 "the code generator refused the entry");
        return mrb_nil_value();
    }
    MRB_PROC_SET_TARGET_CLASS(proc, mrb->object_class);
    mrb_vm_ci_target_class_set(mrb->c->ci, mrb->object_class);
    /* A block an entry made keeps the top level's locals in an environment:
     * give it room for those this entry adds. */
    struct REnv *environment = mrb_vm_ci_env(mrb->c->cibase);
    if (environment != NULL && MRB_ENV_LEN(environment) < proc->body.irep->nlocals)
    {
        MRB_ENV_SET_LEN(environment, proc->body.irep->nlocals);
    }
    session->ran = true;
    mrb_value value = mrb_top_run(mrb, proc, mrb_top_self(mrb), keep);
    if (mrb->exc != NULL)
    {
        mrb_exc_raise(mrb, mrb_obj_value(mrb->exc));
    }
    mrb_iv_set(mrb, mrb_top_self(mrb), mrb_intern_lit(mrb, TB_SCRIPT_SESSION_LAST), value);
    return mrb_nil_value();
}

static mrb_value tb_script_session_inspect(mrb_state *mrb, void *userdata)
{
    const mrb_value *value = (const mrb_value *)userdata;
    return mrb_inspect(mrb, *value);
}

/* Keeps the last value's inspect and class, as the session gives them. */
static void tb_script_session_keep(tb_script_session *session, tb_script_value *value)
{
    mrb_state *mrb = session->script->mrb;
    mrb_value last =
        mrb_iv_get(mrb, mrb_top_self(mrb), mrb_intern_lit(mrb, TB_SCRIPT_SESSION_LAST));
    mrb_bool raised = FALSE;
    mrb_value text = mrb_protect_error(mrb, tb_script_session_inspect, &last, &raised);
    mrb->exc = NULL;
    const bool failed = raised || !mrb_string_p(text);
    if (failed)
    {
        text = mrb_any_to_s(mrb, last);
    }
    tb_free(session->inspect);
    tb_str_free(NULL, session->class_name);
    session->inspect_length = (size_t)RSTRING_LEN(text);
    session->inspect = (char *)tb_malloc(session->inspect_length + 1);
    memcpy(session->inspect, RSTRING_PTR(text), session->inspect_length);
    session->inspect[session->inspect_length] = '\0';
    session->class_name = tb_str_dup(NULL, mrb_obj_classname(mrb, last));
    if (value != NULL)
    {
        value->inspect = session->inspect;
        value->length = session->inspect_length;
        value->class_name = session->class_name;
        value->inspect_failed = failed;
    }
}

/* Moves the next entry's first line past this one's last. */
static void tb_script_session_advance(tb_script_session *session, const char *source, size_t length)
{
    uint32_t line = session->context->lineno;
    line++;
    for (size_t index = 0; index < length; index++)
    {
        if (source[index] == '\n')
        {
            line++;
        }
    }
    session->context->lineno = line > UINT16_MAX ? UINT16_MAX : (uint16_t)line;
}

tb_script_result tb_script_session_eval(tb_script_session *session, const char *source,
                                        size_t length, tb_script_value *value)
{
    TB_ASSERT(session != NULL && (source != NULL || length == 0));
    if (value != NULL)
    {
        *value = TB_LITERAL(tb_script_value){0};
    }
    tb_script *script = session->script;
    tb_script_clear_error(script);
    if (length > TB_SCRIPT_MOST_SOURCE)
    {
        return tb_script_fail(script, TB_SCRIPT_LIMIT, "", "the entry is too large to evaluate",
                              session->name, 0, "");
    }
    mrb_state *mrb = script->mrb;
    int arena = mrb_gc_arena_save(mrb);
    tb_script_session_eval_job job = {0};
    job.session = session;
    job.source = source == NULL ? "" : source;
    job.length = length;
    mrb_bool raised = FALSE;
    mrb_value exception = mrb_protect_error(mrb, tb_script_session_run, &job, &raised);
    if (job.parser != NULL)
    {
        mrb_parser_free(job.parser);
    }
    tb_script_result result = TB_SCRIPT_OK;
    if (job.syntax_error)
    {
        result = tb_script_fail(script, TB_SCRIPT_SYNTAX_ERROR, "SyntaxError", job.message,
                                session->name, job.line, "");
    }
    else if (raised)
    {
        mrb->exc = mrb_obj_ptr(exception);
        result = tb_script_fail_raised(script);
    }
    else
    {
        tb_script_session_keep(session, value);
    }
    tb_script_session_advance(session, job.source, length);
    tb_str_free(NULL, job.message);
    mrb_gc_arena_restore(mrb, arena);
    return result;
}

/* ---------------------------------------------------------------------------
 * Names.
 * ------------------------------------------------------------------------- */

/* Methods Ruby calls and a person does not: hooks, and mruby's own. */
static const char *const tb_script_hooks[] = {"initialize",
                                              "initialize_copy",
                                              "method_missing",
                                              "respond_to_missing?",
                                              "singleton_method_added",
                                              "singleton_method_removed",
                                              "singleton_method_undefined"};

/* Kernel's functions, which Ruby keeps private so that they are called with
 * no receiver: mruby makes them public, and they are no object's members. */
static const char *const tb_script_functions[] = {"Array",
                                                  "Float",
                                                  "Hash",
                                                  "Integer",
                                                  "String",
                                                  "abort",
                                                  "binding",
                                                  "block_given?",
                                                  "caller",
                                                  "catch",
                                                  "exit",
                                                  "fail",
                                                  "format",
                                                  "gets",
                                                  "iterator?",
                                                  "lambda",
                                                  "loop",
                                                  "p",
                                                  "print",
                                                  "proc",
                                                  "puts",
                                                  "raise",
                                                  "rand",
                                                  "require",
                                                  "require_relative",
                                                  "sleep",
                                                  "sprintf",
                                                  "srand",
                                                  "throw",
                                                  "warn"};

static bool tb_script_is_listed(const char *const *list, size_t count, const char *name,
                                size_t length)
{
    for (size_t index = 0; index < count; index++)
    {
        if (tb_str_length(list[index]) == length && memcmp(list[index], name, length) == 0)
        {
            return true;
        }
    }
    return false;
}

static bool tb_script_is_hook(const char *name, size_t length)
{
    /* A name that begins with two underscores is the runtime's own. */
    if (length >= 2 && name[0] == '_' && name[1] == '_')
    {
        return true;
    }
    return tb_script_is_listed(tb_script_hooks,
                               sizeof(tb_script_hooks) / sizeof(tb_script_hooks[0]), name, length);
}

/* Whether a symbol's name is one a person types after a receiver or at the
 * start of an entry: a name, and not an operator such as "+" or "[]". */
static bool tb_script_is_name(const char *name, size_t length)
{
    if (length == 0)
    {
        return false;
    }
    const unsigned char first = (unsigned char)name[0];
    return first == '_' || (first >= 'a' && first <= 'z') || (first >= 'A' && first <= 'Z') ||
           first >= 0x80;
}

static bool tb_script_is_constant_name(const char *name, size_t length)
{
    return length > 0 && name[0] >= 'A' && name[0] <= 'Z';
}

/* One method a class of a chain has, in the order the chain was walked. */
typedef struct tb_script_method_entry
{
    mrb_sym symbol;
    size_t order;
    bool hidden; /* undefined there, or not visible to the caller */
} tb_script_method_entry;

typedef struct tb_script_method_walk
{
    tb_array *entries;
    bool public_only;
    /* Whether the class walked now is Kernel, whose functions a receiver hides. */
    bool kernel;
} tb_script_method_walk;

static int tb_script_collect_method(mrb_state *mrb, mrb_sym symbol, mrb_method_t method, void *data)
{
    tb_script_method_walk *walk = (tb_script_method_walk *)data;
    tb_script_method_entry entry = {0};
    entry.symbol = symbol;
    entry.order = tb_array_length(walk->entries);
    entry.hidden = MRB_METHOD_UNDEF_P(method) ||
                   (walk->public_only && MRB_METHOD_VISIBILITY(method) != MRB_METHOD_PUBLIC_FL);
    if (walk->public_only && walk->kernel && !entry.hidden)
    {
        mrb_int length = 0;
        const char *name = mrb_sym_name_len(mrb, symbol, &length);
        entry.hidden = name != NULL && tb_script_is_listed(tb_script_functions,
                                                           sizeof(tb_script_functions) /
                                                               sizeof(tb_script_functions[0]),
                                                           name, (size_t)length);
    }
    tb_array_push(walk->entries, &entry);
    return 0;
}

static int tb_script_method_compare(const void *left, const void *right, void *context)
{
    (void)context;
    const tb_script_method_entry *a = (const tb_script_method_entry *)left;
    const tb_script_method_entry *b = (const tb_script_method_entry *)right;
    if (a->symbol != b->symbol)
    {
        return a->symbol < b->symbol ? -1 : 1;
    }
    return a->order < b->order ? -1 : (a->order > b->order ? 1 : 0);
}

/* Gives every method a class's chain answers, from its own up: one that a
 * class nearer undefined or hid is not given. */
static void tb_script_give_methods(mrb_state *mrb, struct RClass *start, bool public_only,
                                   tb_script_name_function *each, void *context)
{
    tb_script_method_walk walk = {TB_ARRAY_CREATE(NULL, tb_script_method_entry), public_only,
                                  false};
    for (struct RClass *klass = start; klass != NULL; klass = klass->super)
    {
        walk.kernel = klass->mt != NULL && klass->mt == mrb->kernel_module->mt;
        mrb_mt_foreach(mrb, klass, tb_script_collect_method, &walk);
    }
    tb_script_method_entry *entries = TB_ARRAY_DATA(walk.entries, tb_script_method_entry);
    const size_t count = tb_array_length(walk.entries);
    tb_sort_stable(entries, count, sizeof(*entries), tb_script_method_compare, NULL, NULL);
    for (size_t index = 0; index < count; index++)
    {
        const bool nearest = index == 0 || entries[index - 1].symbol != entries[index].symbol;
        if (!nearest || entries[index].hidden)
        {
            continue;
        }
        mrb_int length = 0;
        const char *name = mrb_sym_name_len(mrb, entries[index].symbol, &length);
        if (name != NULL && tb_script_is_name(name, (size_t)length) &&
            !tb_script_is_hook(name, (size_t)length))
        {
            each(context, TB_SCRIPT_NAME_METHOD, name, (size_t)length);
        }
    }
    tb_array_destroy(walk.entries);
}

typedef struct tb_script_variable_walk
{
    tb_script_name_function *each;
    void *context;
    tb_script_name_kind kind;
    char first; /* the first byte a name of the kind has; '\0' for a constant */
} tb_script_variable_walk;

static int tb_script_collect_variable(mrb_state *mrb, mrb_sym symbol, mrb_value value, void *data)
{
    (void)value;
    const tb_script_variable_walk *walk = (const tb_script_variable_walk *)data;
    mrb_int length = 0;
    const char *name = mrb_sym_name_len(mrb, symbol, &length);
    if (name == NULL || length == 0)
    {
        return 0;
    }
    const bool wanted = walk->first == '\0'
                            ? tb_script_is_constant_name(name, (size_t)length)
                            : name[0] == walk->first && (length < 2 || name[1] != walk->first);
    if (wanted)
    {
        walk->each(walk->context, walk->kind, name, (size_t)length);
    }
    return 0;
}

void tb_script_session_names(tb_script_session *session, tb_script_name_function *each,
                             void *context)
{
    TB_ASSERT(session != NULL && each != NULL);
    mrb_state *mrb = session->script->mrb;
    int arena = mrb_gc_arena_save(mrb);
    const mrb_ccontext *own = session->context;
    for (int index = 0; index < own->slen; index++)
    {
        mrb_int length = 0;
        const char *name = mrb_sym_name_len(mrb, own->syms[index], &length);
        if (name != NULL && tb_script_is_name(name, (size_t)length))
        {
            each(context, TB_SCRIPT_NAME_LOCAL, name, (size_t)length);
        }
    }
    mrb_value top = mrb_top_self(mrb);
    tb_script_variable_walk walk = {each, context, TB_SCRIPT_NAME_INSTANCE_VARIABLE, '@'};
    mrb_iv_foreach(mrb, top, tb_script_collect_variable, &walk);
    walk = TB_LITERAL(tb_script_variable_walk){each, context, TB_SCRIPT_NAME_GLOBAL, '$'};
    mrb_gv_foreach(mrb, tb_script_collect_variable, &walk);
    walk = TB_LITERAL(tb_script_variable_walk){each, context, TB_SCRIPT_NAME_CONSTANT, '\0'};
    mrb_iv_foreach(mrb, mrb_obj_value(mrb->object_class), tb_script_collect_variable, &walk);
    tb_script_give_methods(mrb, mrb_class(mrb, top), false, each, context);
    for (size_t index = 0; index < sizeof(tb_script_keywords) / sizeof(tb_script_keywords[0]);
         index++)
    {
        each(context, TB_SCRIPT_NAME_KEYWORD, tb_script_keywords[index],
             tb_str_length(tb_script_keywords[index]));
    }
    mrb_gc_arena_restore(mrb, arena);
}

/* ---------------------------------------------------------------------------
 * Members: the receiver found without running code.
 * ------------------------------------------------------------------------- */

static bool tb_script_is_identifier_byte(unsigned char c)
{
    return c == '_' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
           c >= 0x80;
}

static bool tb_script_is_identifier(const char *text, size_t length)
{
    if (length == 0 || (text[0] >= '0' && text[0] <= '9'))
    {
        return false;
    }
    for (size_t index = 0; index < length; index++)
    {
        if (!tb_script_is_identifier_byte((unsigned char)text[index]))
        {
            return false;
        }
    }
    return true;
}

/* Whether a text is a number: digits, with '_' between them, an optional
 * sign and one '.' between digits. Sets *is_float for one with a '.'. */
static bool tb_script_is_number(const char *text, size_t length, bool *is_float)
{
    size_t index = 0;
    *is_float = false;
    if (index < length && (text[index] == '-' || text[index] == '+'))
    {
        index++;
    }
    size_t digits = 0;
    for (; index < length; index++)
    {
        const char c = text[index];
        if (c >= '0' && c <= '9')
        {
            digits++;
        }
        else if (c == '.' && !*is_float && digits > 0 && index + 1 < length)
        {
            *is_float = true;
        }
        else if (c != '_' || digits == 0)
        {
            return false;
        }
    }
    return digits > 0;
}

/* A value of a local variable of the session, which lives in the state's
 * top-level frame. */
static bool tb_script_session_local(tb_script_session *session, const char *name, size_t length,
                                    mrb_value *value)
{
    mrb_state *mrb = session->script->mrb;
    const mrb_ccontext *own = session->context;
    const mrb_sym symbol = mrb_intern_check(mrb, name, length);
    if (symbol == 0 || !session->ran || mrb->c->ci != mrb->c->cibase)
    {
        return false;
    }
    for (int index = 0; index < own->slen; index++)
    {
        const mrb_value *slot = mrb->c->stbase + index + 1;
        if (own->syms[index] == symbol && slot < mrb->c->stend)
        {
            *value = *slot;
            return true;
        }
    }
    return false;
}

/* The module a constant's path names, `Badger::Math` or `::Object`, each
 * constant found where it is defined, so that none is loaded or missed. */
static bool tb_script_session_constant(mrb_state *mrb, const char *text, size_t length,
                                       mrb_value *value)
{
    mrb_value at = mrb_obj_value(mrb->object_class);
    size_t index = 0;
    if (length >= 2 && text[0] == ':' && text[1] == ':')
    {
        index = 2;
    }
    if (index == length)
    {
        return false;
    }
    while (index < length)
    {
        size_t end = index;
        while (end < length && text[end] != ':')
        {
            end++;
        }
        if (!tb_script_is_constant_name(text + index, end - index) ||
            !tb_script_is_identifier(text + index, end - index))
        {
            return false;
        }
        if (!mrb_class_p(at) && !mrb_module_p(at) && !mrb_sclass_p(at))
        {
            return false;
        }
        const mrb_sym symbol = mrb_intern_check(mrb, text + index, end - index);
        if (symbol == 0 || !mrb_const_defined_at(mrb, at, symbol))
        {
            return false;
        }
        at = mrb_const_get(mrb, at, symbol);
        if (end == length)
        {
            break;
        }
        if (end + 2 > length || text[end + 1] != ':' || end + 2 == length)
        {
            return false;
        }
        index = end + 2;
    }
    *value = at;
    return true;
}

/* The class of a literal, by its first and last characters; NULL for none. */
static struct RClass *tb_script_literal_class(mrb_state *mrb, const char *text, size_t length)
{
    bool is_float = false;
    if (tb_script_is_number(text, length, &is_float))
    {
        return is_float ? mrb->float_class : mrb->integer_class;
    }
    const char first = text[0];
    const char last = text[length - 1];
    if (length >= 2 && (first == '"' || first == '\'') && last == first)
    {
        return mrb->string_class;
    }
    if (length >= 2 && first == ':' && text[1] != ':')
    {
        return mrb->symbol_class;
    }
    if (length >= 2 && first == '[' && last == ']')
    {
        return mrb->array_class;
    }
    if (length >= 2 && first == '{' && last == '}')
    {
        return mrb->hash_class;
    }
    return NULL;
}

typedef struct tb_script_members_job
{
    tb_script_session *session;
    const char *receiver;
    size_t length;
    tb_script_member_kind kind;
    tb_script_name_function *each;
    void *context;
    bool found;
} tb_script_members_job;

/* Finds the receiver: a value, or for a literal only its class. */
static bool tb_script_session_receiver(tb_script_session *session, const char *text, size_t length,
                                       mrb_value *value, struct RClass **klass)
{
    mrb_state *mrb = session->script->mrb;
    *klass = NULL;
    if (length == 4 && memcmp(text, "self", 4) == 0)
    {
        *value = mrb_top_self(mrb);
        return true;
    }
    if (length == 3 && memcmp(text, "nil", 3) == 0)
    {
        *value = mrb_nil_value();
        return true;
    }
    if (length == 4 && memcmp(text, "true", 4) == 0)
    {
        *value = mrb_true_value();
        return true;
    }
    if (length == 5 && memcmp(text, "false", 5) == 0)
    {
        *value = mrb_false_value();
        return true;
    }
    if (length >= 2 && text[0] == '@' && text[1] != '@' &&
        tb_script_is_identifier(text + 1, length - 1))
    {
        const mrb_sym symbol = mrb_intern_check(mrb, text, length);
        if (symbol == 0 || !mrb_iv_defined(mrb, mrb_top_self(mrb), symbol))
        {
            return false;
        }
        *value = mrb_iv_get(mrb, mrb_top_self(mrb), symbol);
        return true;
    }
    if (length >= 2 && text[0] == '$' && tb_script_is_identifier(text + 1, length - 1))
    {
        const mrb_sym symbol = mrb_intern_check(mrb, text, length);
        if (symbol == 0)
        {
            return false;
        }
        *value = mrb_gv_get(mrb, symbol);
        return true;
    }
    if (tb_script_is_identifier(text, length) && !tb_script_is_constant_name(text, length))
    {
        return tb_script_session_local(session, text, length, value);
    }
    if (tb_script_session_constant(mrb, text, length, value))
    {
        return true;
    }
    *klass = tb_script_literal_class(mrb, text, length);
    return *klass != NULL;
}

static mrb_value tb_script_session_give_members(mrb_state *mrb, void *userdata)
{
    tb_script_members_job *job = (tb_script_members_job *)userdata;
    mrb_value value = mrb_nil_value();
    struct RClass *klass = NULL;
    if (!tb_script_session_receiver(job->session, job->receiver, job->length, &value, &klass))
    {
        return mrb_nil_value();
    }
    job->found = true;
    if (klass != NULL)
    {
        if (job->kind == TB_SCRIPT_MEMBER_METHODS)
        {
            tb_script_give_methods(mrb, klass, true, job->each, job->context);
        }
        return mrb_nil_value();
    }
    if (job->kind == TB_SCRIPT_MEMBER_CONSTANTS)
    {
        if (!mrb_class_p(value) && !mrb_module_p(value))
        {
            job->found = false;
            return mrb_nil_value();
        }
        tb_script_variable_walk walk = {job->each, job->context, TB_SCRIPT_NAME_CONSTANT, '\0'};
        mrb_iv_foreach(mrb, value, tb_script_collect_variable, &walk);
    }
    tb_script_give_methods(mrb, mrb_class(mrb, value), true, job->each, job->context);
    return mrb_nil_value();
}

tb_script_result tb_script_session_members(tb_script_session *session, const char *receiver,
                                           size_t length, tb_script_member_kind kind,
                                           tb_script_name_function *each, void *context)
{
    TB_ASSERT(session != NULL && (receiver != NULL || length == 0) && each != NULL);
    while (length > 0 && (receiver[0] == ' ' || receiver[0] == '\t'))
    {
        receiver++;
        length--;
    }
    while (length > 0 && (receiver[length - 1] == ' ' || receiver[length - 1] == '\t'))
    {
        length--;
    }
    if (length == 0)
    {
        return TB_SCRIPT_NOT_FOUND;
    }
    mrb_state *mrb = session->script->mrb;
    int arena = mrb_gc_arena_save(mrb);
    tb_script_members_job job = {session, receiver, length, kind, each, context, false};
    mrb_bool raised = FALSE;
    (void)mrb_protect_error(mrb, tb_script_session_give_members, &job, &raised);
    mrb->exc = NULL;
    mrb_gc_arena_restore(mrb, arena);
    return job.found && !raised ? TB_SCRIPT_OK : TB_SCRIPT_NOT_FOUND;
}

/* ---------------------------------------------------------------------------
 * Files a require may name.
 * ------------------------------------------------------------------------- */

typedef struct tb_script_files_walk
{
    tb_script_name_function *each;
    void *context;
} tb_script_files_walk;

static void tb_script_give_file(void *context, const char *name, size_t length,
                                const tb_vfs_info *info)
{
    const tb_script_files_walk *walk = (const tb_script_files_walk *)context;
    const char suffix[] = ".rb";
    const size_t suffix_length = sizeof(suffix) - 1;
    if (info->kind == TB_VFS_DIRECTORY)
    {
        char *directory = tb_fmt_string(NULL, "%.*s/", (int)length, name);
        walk->each(walk->context, TB_SCRIPT_NAME_DIRECTORY, directory, length + 1);
        tb_str_free(NULL, directory);
    }
    else if (length > suffix_length &&
             memcmp(name + length - suffix_length, suffix, suffix_length) == 0)
    {
        walk->each(walk->context, TB_SCRIPT_NAME_FILE, name, length - suffix_length);
    }
}

/* Whether a directory a caller asks about climbs out of a root. */
static bool tb_script_climbs(const char *directory, size_t length)
{
    size_t start = 0;
    while (start <= length)
    {
        size_t end = start;
        while (end < length && directory[end] != '/')
        {
            end++;
        }
        const size_t part = end - start;
        if ((part == 2 && directory[start] == '.' && directory[start + 1] == '.') ||
            (part == 1 && directory[start] == '.') || part == 0)
        {
            return true;
        }
        start = end + 1;
    }
    return false;
}

tb_script_result tb_script_files(tb_script *script, const char *directory, size_t length,
                                 tb_script_name_function *each, void *context)
{
    TB_ASSERT(script != NULL && (directory != NULL || length == 0) && each != NULL);
    char *asked = tb_str_sub(NULL, directory == NULL ? "" : directory, 0, length);
    if (length > 0 && (tb_script_name_fault(asked) != NULL || tb_script_climbs(asked, length)))
    {
        tb_str_free(NULL, asked);
        return TB_SCRIPT_INVALID;
    }
    tb_script_files_walk walk = {each, context};
    bool found = false;
    for (size_t index = 0; index < script->root_count; index++)
    {
        const char *root = script->roots[index];
        char *path =
            tb_fmt_string(NULL, "%s%s%s", root, root[0] != '\0' && length > 0 ? "/" : "", asked);
        if (tb_vfs_list(script->vfs, path, tb_str_length(path), tb_script_give_file, &walk) ==
            TB_VFS_OK)
        {
            found = true;
        }
        tb_str_free(NULL, path);
    }
    tb_str_free(NULL, asked);
    return found ? TB_SCRIPT_OK : TB_SCRIPT_NOT_FOUND;
}
