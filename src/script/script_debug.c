/* The debugger of badger/script.h: breakpoints, stepping, frames, variables,
 * expressions and watches, on the VM's code fetch and raise hooks. A build
 * without TB_SCRIPT_DEBUGGER compiles no hook into the VM, and the functions
 * here report the debugger unavailable. */

#include "badger/script.h"

#include "script_internal.h"

#include "badger/assert.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifndef TB_SCRIPT_DEBUGGER

bool tb_script_debugger_available(void)
{
    return false;
}

tb_script_result tb_script_debugger_attach(tb_script *script,
                                           const tb_script_debugger_config *config,
                                           tb_script_debugger **debugger)
{
    TB_ASSERT(script != NULL && config != NULL && debugger != NULL);
    *debugger = NULL;
    tb_script_clear_error(script);
    return tb_script_fail(script, TB_SCRIPT_UNAVAILABLE, "NotImplementedError",
                          "this build carries no debugger: build Debug, or with "
                          "TB_SCRIPT_DEBUGGER on, in any configuration but Release",
                          "", 0, "");
}

void tb_script_debugger_detach(tb_script_debugger *debugger)
{
    TB_ASSERT_MSG(debugger == NULL, "this build carries no debugger, so none can be given");
}

/* No debugger exists to be given to the rest: each is a caller's error. */

tb_script_result tb_script_debugger_break_line(tb_script_debugger *debugger, const char *file,
                                               int32_t line, const char *condition, int *id)
{
    (void)file;
    (void)line;
    (void)condition;
    (void)id;
    TB_ASSERT_MSG(debugger == NULL, "this build carries no debugger, so none can be given");
    return TB_SCRIPT_UNAVAILABLE;
}

tb_script_result tb_script_debugger_break_method(tb_script_debugger *debugger, const char *method,
                                                 const char *condition, int *id)
{
    (void)method;
    (void)condition;
    (void)id;
    TB_ASSERT_MSG(debugger == NULL, "this build carries no debugger, so none can be given");
    return TB_SCRIPT_UNAVAILABLE;
}

tb_script_result tb_script_debugger_watch(tb_script_debugger *debugger, const char *expression,
                                          int *id)
{
    (void)expression;
    (void)id;
    TB_ASSERT_MSG(debugger == NULL, "this build carries no debugger, so none can be given");
    return TB_SCRIPT_UNAVAILABLE;
}

bool tb_script_debugger_delete(tb_script_debugger *debugger, int id)
{
    (void)id;
    TB_ASSERT_MSG(debugger == NULL, "this build carries no debugger, so none can be given");
    return false;
}

size_t tb_script_debugger_frame_count(const tb_script_debugger *debugger)
{
    TB_ASSERT_MSG(debugger == NULL, "this build carries no debugger, so none can be given");
    return 0;
}

void tb_script_debugger_frame(tb_script_debugger *debugger, size_t index, tb_script_frame *frame)
{
    (void)index;
    (void)frame;
    TB_ASSERT_MSG(debugger == NULL, "this build carries no debugger, so none can be given");
}

bool tb_script_debugger_select(tb_script_debugger *debugger, size_t index)
{
    (void)index;
    TB_ASSERT_MSG(debugger == NULL, "this build carries no debugger, so none can be given");
    return false;
}

size_t tb_script_debugger_variable_count(tb_script_debugger *debugger, tb_script_variables which)
{
    (void)which;
    TB_ASSERT_MSG(debugger == NULL, "this build carries no debugger, so none can be given");
    return 0;
}

void tb_script_debugger_variable(tb_script_debugger *debugger, tb_script_variables which,
                                 size_t index, const char **name, const char **value)
{
    (void)which;
    (void)index;
    (void)name;
    (void)value;
    TB_ASSERT_MSG(debugger == NULL, "this build carries no debugger, so none can be given");
}

tb_script_result tb_script_debugger_evaluate(tb_script_debugger *debugger, const char *expression,
                                             const char **value)
{
    (void)expression;
    (void)value;
    TB_ASSERT_MSG(debugger == NULL, "this build carries no debugger, so none can be given");
    return TB_SCRIPT_UNAVAILABLE;
}

#else

#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/str.h"

#include <mruby.h>
#include <mruby/array.h>
#include <mruby/class.h>
#include <mruby/compile.h>
#include <mruby/debug.h>
#include <mruby/error.h>
#include <mruby/internal.h>
#include <mruby/irep.h>
#include <mruby/presym.h>
#include <mruby/proc.h>
#include <mruby/string.h>
#include <mruby/variable.h>

/* The name the debugger's own Ruby is compiled under. */
#define TB_SCRIPT_DEBUG_FILE "(debugger)"

typedef enum tb_script_point_kind
{
    TB_SCRIPT_POINT_LINE,
    TB_SCRIPT_POINT_METHOD,
    TB_SCRIPT_POINT_WATCH,
} tb_script_point_kind;

/* A breakpoint or a watch. */
typedef struct tb_script_point
{
    int id;
    tb_script_point_kind kind;
    char *file;      /* A line's. */
    int32_t line;    /* A line's. */
    char *method;    /* A method's. */
    char *condition; /* A line's or a method's; NULL for none. */
    /* A watch's: its expression, compiled into a Proc and kept from the
     * collector, and its value when last seen, as inspect gives it. */
    char *expression;
    mrb_value proc;
    char *seen;
} tb_script_point;

/* Names and values as inspect gives them, owned. */
typedef struct tb_script_debug_list
{
    char **names;
    char **values;
    size_t count;
    size_t capacity;
    bool made;
} tb_script_debug_list;

struct tb_script_debugger
{
    tb_script *script;
    tb_script_debugger_config config;
    tb_script_point *points;
    size_t point_count;
    size_t point_capacity;
    int next_id;

    /* Where the VM last was, so a new line is told from the next
     * instruction of the same one. */
    const struct mrb_irep *last_irep;
    int32_t last_line;
    ptrdiff_t last_depth;
    const struct mrb_context *last_context;

    /* How it goes on, and from where. */
    tb_script_resume mode;
    const struct mrb_irep *from_irep;
    int32_t from_line;
    ptrdiff_t from_depth;
    const struct mrb_context *from_context;

    /* The exception last stopped for, which the VM raises again as it
     * unwinds through each loop it runs. */
    const struct RObject *reported;

    /* A stop. */
    bool stopped;
    bool exact_top;
    size_t selected;
    char **kept;
    size_t kept_count;
    size_t kept_capacity;
    tb_script_debug_list variables[2];
};

/* ---------------------------------------------------------------------------
 * Small parts.
 * ------------------------------------------------------------------------- */

/* Keeps a string until the debugger resumes, and returns it. */
static const char *tb_script_debug_keep(tb_script_debugger *debugger, char *text)
{
    if (debugger->kept_count == debugger->kept_capacity)
    {
        size_t capacity = debugger->kept_capacity == 0 ? 16 : debugger->kept_capacity * 2;
        debugger->kept = (char **)tb_realloc_array(debugger->kept, capacity, sizeof(char *));
        debugger->kept_capacity = capacity;
    }
    debugger->kept[debugger->kept_count] = text;
    debugger->kept_count += 1;
    return text;
}

static void tb_script_debug_list_push(tb_script_debug_list *list, char *name, char *value)
{
    if (list->count == list->capacity)
    {
        size_t capacity = list->capacity == 0 ? 8 : list->capacity * 2;
        list->names = (char **)tb_realloc_array(list->names, capacity, sizeof(char *));
        list->values = (char **)tb_realloc_array(list->values, capacity, sizeof(char *));
        list->capacity = capacity;
    }
    list->names[list->count] = name;
    list->values[list->count] = value;
    list->count += 1;
}

/* Orders a list by name: a table's order is not its own. */
static void tb_script_debug_list_sort(tb_script_debug_list *list)
{
    for (size_t index = 1; index < list->count; index++)
    {
        char *name = list->names[index];
        char *value = list->values[index];
        size_t at = index;
        while (at > 0 && tb_str_compare(list->names[at - 1], name) > 0)
        {
            list->names[at] = list->names[at - 1];
            list->values[at] = list->values[at - 1];
            at -= 1;
        }
        list->names[at] = name;
        list->values[at] = value;
    }
}

static void tb_script_debug_list_release(tb_script_debug_list *list)
{
    for (size_t index = 0; index < list->count; index++)
    {
        tb_str_free(NULL, list->names[index]);
        tb_str_free(NULL, list->values[index]);
    }
    tb_free(list->names);
    tb_free(list->values);
    *list = TB_LITERAL(tb_script_debug_list){0};
}

/* Forgets what a stop made: its strings and its variables. */
static void tb_script_debug_forget(tb_script_debugger *debugger)
{
    for (size_t index = 0; index < debugger->kept_count; index++)
    {
        tb_str_free(NULL, debugger->kept[index]);
    }
    debugger->kept_count = 0;
    tb_script_debug_list_release(&debugger->variables[TB_SCRIPT_LOCALS]);
    tb_script_debug_list_release(&debugger->variables[TB_SCRIPT_INSTANCE_VARIABLES]);
}

/* The VM's hooks, set aside while the debugger runs Ruby of its own. */
typedef struct tb_script_debug_hooks
{
    mrb_code_fetch_hook fetch;
    mrb_raise_hook raise;
} tb_script_debug_hooks;

static tb_script_debug_hooks tb_script_debug_quiet(mrb_state *mrb)
{
    tb_script_debug_hooks hooks = {mrb->code_fetch_hook, mrb->raise_hook};
    mrb->code_fetch_hook = NULL;
    mrb->raise_hook = NULL;
    return hooks;
}

static void tb_script_debug_loud(mrb_state *mrb, tb_script_debug_hooks hooks)
{
    mrb->code_fetch_hook = hooks.fetch;
    mrb->raise_hook = hooks.raise;
}

/* Runs `body` protected; true when it returned, false when it raised. What
 * it raised is cleared, and given through `exception` when that is not NULL. */
static bool tb_script_debug_protect(mrb_state *mrb, mrb_protect_error_func *body, void *userdata,
                                    mrb_value *exception)
{
    mrb_bool raised = FALSE;
    mrb_value result = mrb_protect_error(mrb, body, userdata, &raised);
    mrb->exc = NULL;
    if (exception != NULL)
    {
        *exception = raised ? result : mrb_nil_value();
    }
    return !raised;
}

typedef struct tb_script_debug_text
{
    mrb_value value;
    char *text;
} tb_script_debug_text;

static mrb_value tb_script_debug_inspect_body(mrb_state *mrb, void *userdata)
{
    tb_script_debug_text *job = (tb_script_debug_text *)userdata;
    mrb_value text = mrb_inspect(mrb, job->value);
    job->text = tb_script_copy(RSTRING_PTR(text), (size_t)RSTRING_LEN(text));
    return mrb_nil_value();
}

static mrb_value tb_script_debug_describe_body(mrb_state *mrb, void *userdata)
{
    tb_script_debug_text *job = (tb_script_debug_text *)userdata;
    mrb_value message =
        mrb_obj_as_string(mrb, mrb_funcall_id(mrb, job->value, MRB_SYM(message), 0));
    job->text = tb_fmt_string(NULL, "%s: %s", mrb_obj_classname(mrb, job->value),
                              mrb_string_cstr(mrb, message));
    return mrb_nil_value();
}

/* An exception's class and message, owned. */
static char *tb_script_debug_describe(mrb_state *mrb, mrb_value exception)
{
    tb_script_debug_text job = {exception, NULL};
    if (!tb_script_debug_protect(mrb, tb_script_debug_describe_body, &job, NULL) ||
        job.text == NULL)
    {
        tb_str_free(NULL, job.text);
        return tb_str_dup(NULL, "an exception that cannot be described");
    }
    return job.text;
}

/* A value as inspect gives it, owned; what inspect raised, when it raised. */
static char *tb_script_debug_inspect(mrb_state *mrb, mrb_value value)
{
    tb_script_debug_text job = {value, NULL};
    mrb_value exception = mrb_nil_value();
    if (tb_script_debug_protect(mrb, tb_script_debug_inspect_body, &job, &exception) &&
        job.text != NULL)
    {
        return job.text;
    }
    tb_str_free(NULL, job.text);
    char *why = tb_script_debug_describe(mrb, exception);
    char *text = tb_fmt_string(NULL, "#<inspect raised %s>", why);
    tb_str_free(NULL, why);
    return text;
}

/* ---------------------------------------------------------------------------
 * Frames.
 * ------------------------------------------------------------------------- */

static size_t tb_script_debug_frame_total(const mrb_state *mrb)
{
    return (size_t)(mrb->c->ci - mrb->c->cibase) + 1;
}

static const mrb_callinfo *tb_script_debug_ci(const mrb_state *mrb, size_t index)
{
    return mrb->c->ci - index;
}

static bool tb_script_debug_ruby_p(const mrb_callinfo *ci)
{
    return ci->proc != NULL && !MRB_PROC_CFUNC_P(ci->proc) && ci->proc->body.irep != NULL &&
           ci->pc != NULL;
}

/* The instruction a frame is at: the innermost one's, at a line, is the one
 * about to run; any other is in the call it waits on, before its pc. */
static uint32_t tb_script_debug_offset(const tb_script_debugger *debugger, const mrb_callinfo *ci,
                                       size_t index)
{
    uint32_t offset = (uint32_t)(ci->pc - ci->proc->body.irep->iseq);
    bool exact = index == 0 && debugger->exact_top;
    if (!exact && offset > 0)
    {
        offset -= 1;
    }
    return offset;
}

typedef struct tb_script_debug_naming
{
    const mrb_callinfo *ci;
    char *name;
} tb_script_debug_naming;

static mrb_value tb_script_debug_name_body(mrb_state *mrb, void *userdata)
{
    tb_script_debug_naming *naming = (tb_script_debug_naming *)userdata;
    const mrb_callinfo *ci = naming->ci;
    mrb_value method = mrb_sym_str(mrb, ci->mid);
    struct RClass *owner = mrb_vm_ci_target_class(ci);
    const char *separator = "#";
    if (owner != NULL && owner->tt == MRB_TT_SCLASS)
    {
        mrb_value attached = mrb_obj_iv_get(mrb, (struct RObject *)owner, MRB_SYM(__attached__));
        bool of_class = mrb_type(attached) == MRB_TT_CLASS || mrb_type(attached) == MRB_TT_MODULE;
        owner = of_class ? mrb_class_ptr(attached) : mrb_obj_class(mrb, attached);
        separator = of_class ? "." : "#";
    }
    if (owner == NULL)
    {
        naming->name = tb_str_dup(NULL, mrb_string_cstr(mrb, method));
        return mrb_nil_value();
    }
    naming->name = tb_fmt_string(NULL, "%s%s%s", mrb_class_name(mrb, owner), separator,
                                 mrb_string_cstr(mrb, method));
    return mrb_nil_value();
}

/* "Ship#fire", "Ship.make", or "" at the top of a file; owned. */
static char *tb_script_debug_method(mrb_state *mrb, const mrb_callinfo *ci)
{
    if (ci->mid == 0)
    {
        return tb_str_dup(NULL, "");
    }
    tb_script_debug_naming naming = {ci, NULL};
    if (!tb_script_debug_protect(mrb, tb_script_debug_name_body, &naming, NULL) ||
        naming.name == NULL)
    {
        tb_str_free(NULL, naming.name);
        return tb_str_dup(NULL, "");
    }
    return naming.name;
}

static void tb_script_debug_frame_fill(tb_script_debugger *debugger, size_t index,
                                       tb_script_frame *frame)
{
    mrb_state *mrb = debugger->script->mrb;
    const mrb_callinfo *ci = tb_script_debug_ci(mrb, index);
    frame->file = "";
    frame->line = 0;
    if (tb_script_debug_ruby_p(ci) && ci->proc->body.irep->debug_info != NULL)
    {
        mrb_irep *irep = ci->proc->body.irep;
        uint32_t offset = tb_script_debug_offset(debugger, ci, index);
        const char *file = mrb_debug_get_filename(mrb, irep, offset);
        int32_t line = mrb_debug_get_line(mrb, irep, offset);
        frame->file = file == NULL ? "" : file;
        frame->line = line < 0 ? 0 : line;
    }
    frame->method = tb_script_debug_keep(debugger, tb_script_debug_method(mrb, ci));
}

/* The innermost frame of Ruby, or 0 when there is none. */
static size_t tb_script_debug_first_ruby(const mrb_state *mrb)
{
    size_t total = tb_script_debug_frame_total(mrb);
    for (size_t index = 0; index < total; index++)
    {
        if (tb_script_debug_ruby_p(tb_script_debug_ci(mrb, index)))
        {
            return index;
        }
    }
    return 0;
}

/* ---------------------------------------------------------------------------
 * Ruby of the debugger's own: conditions, expressions and watches.
 * ------------------------------------------------------------------------- */

static bool tb_script_debug_identifier_p(const char *name, size_t length)
{
    if (length == 0)
    {
        return false;
    }
    char first = name[0];
    if (!(first == '_' || (first >= 'a' && first <= 'z')))
    {
        return false;
    }
    for (size_t index = 1; index < length; index++)
    {
        char each = name[index];
        bool word = each == '_' || (each >= 'a' && each <= 'z') || (each >= 'A' && each <= 'Z') ||
                    (each >= '0' && each <= '9');
        if (!word)
        {
            return false;
        }
    }
    return true;
}

/* A frame's locals that Ruby can name: their names, joined for a block's
 * parameters, and their values. */
typedef struct tb_script_debug_locals
{
    char *parameters;
    mrb_value *values;
    mrb_int count;
} tb_script_debug_locals;

static bool tb_script_debug_local_named(const mrb_state *mrb, const mrb_irep *irep, size_t before,
                                        mrb_sym name)
{
    (void)mrb;
    for (size_t index = 0; index < before; index++)
    {
        if (irep->lv[index] == name)
        {
            return true;
        }
    }
    return false;
}

static tb_script_debug_locals tb_script_debug_locals_of(mrb_state *mrb, const mrb_callinfo *ci,
                                                        tb_script_debug_list *list)
{
    tb_script_debug_locals locals = {tb_str_dup(NULL, ""), NULL, 0};
    if (!tb_script_debug_ruby_p(ci) || ci->proc->body.irep->lv == NULL)
    {
        return locals;
    }
    const mrb_irep *irep = ci->proc->body.irep;
    size_t total = irep->nlocals > 0 ? (size_t)irep->nlocals - 1 : 0;
    locals.values = (mrb_value *)tb_calloc(total == 0 ? 1 : total, sizeof(mrb_value));
    for (size_t index = 0; index < total; index++)
    {
        mrb_sym symbol = irep->lv[index];
        mrb_int length = 0;
        const char *name = symbol == 0 ? NULL : mrb_sym_name_len(mrb, symbol, &length);
        bool usable = name != NULL && tb_script_debug_identifier_p(name, (size_t)length) &&
                      !tb_script_debug_local_named(mrb, irep, index, symbol);
        if (!usable)
        {
            continue;
        }
        mrb_value value = ci->stack[index + 1];
        char *text = tb_script_copy(name, (size_t)length);
        if (list != NULL)
        {
            tb_script_debug_list_push(list, tb_str_dup(NULL, text),
                                      tb_script_debug_inspect(mrb, value));
        }
        char *joined = locals.count == 0 ? tb_str_dup(NULL, text)
                                         : tb_fmt_string(NULL, "%s, %s", locals.parameters, text);
        tb_str_free(NULL, text);
        tb_str_free(NULL, locals.parameters);
        locals.parameters = joined;
        locals.values[locals.count] = value;
        locals.count += 1;
    }
    return locals;
}

static void tb_script_debug_locals_release(tb_script_debug_locals *locals)
{
    tb_str_free(NULL, locals->parameters);
    tb_free(locals->values);
    *locals = TB_LITERAL(tb_script_debug_locals){0};
}

/* One compile of the debugger's Ruby, kept outside the frame that mruby may
 * longjmp out of. The source is a block, `Proc.new do |locals| ... end`: run
 * at the top level it makes the Proc, which is then yielded what to read. */
typedef struct tb_script_debug_job
{
    char *source;
    mrb_ccontext *context;
    struct mrb_parser_state *parser;
    bool syntax_error;
    int32_t line;
    char *message;
    /* To run: the Proc made is yielded these, with `self`. */
    bool run;
    mrb_value self;
    const mrb_value *values;
    mrb_int count;
    /* What it gave: the Proc, kept when asked; and the value's text and truth. */
    bool keep;
    mrb_value proc;
    char *text;
    bool truth;
} tb_script_debug_job;

static mrb_value tb_script_debug_job_body(mrb_state *mrb, void *userdata)
{
    tb_script_debug_job *job = (tb_script_debug_job *)userdata;
    job->context = mrb_ccontext_new(mrb);
    mrb_ccontext_filename(mrb, job->context, TB_SCRIPT_DEBUG_FILE);
    job->context->capture_errors = TRUE;
    job->parser = mrb_parse_nstring(mrb, job->source, tb_str_length(job->source), job->context);
    if (job->parser == NULL)
    {
        mrb_raise_nomemory(mrb);
    }
    if (job->parser->nerr > 0)
    {
        const struct mrb_parser_message *first = &job->parser->error_buffer[0];
        job->syntax_error = true;
        /* The expression begins on the source's second line. */
        job->line = first->lineno > 1 ? first->lineno - 1 : 1;
        job->message = tb_str_dup(NULL, first->message == NULL ? "" : first->message);
        return mrb_nil_value();
    }
    struct RProc *top = mrb_generate_code(mrb, job->parser);
    if (top == NULL)
    {
        mrb_raise_nomemory(mrb);
    }
    MRB_PROC_SET_TARGET_CLASS(top, mrb->object_class);
    mrb_value made = mrb_yield_with_class(mrb, mrb_obj_value(top), 0, NULL, mrb_top_self(mrb),
                                          mrb->object_class);
    if (job->keep)
    {
        mrb_gc_register(mrb, made);
        job->proc = made;
    }
    if (!job->run)
    {
        return mrb_nil_value();
    }
    mrb_value value = mrb_yield_with_class(mrb, made, job->count, job->values, job->self,
                                           mrb_class(mrb, job->self));
    job->truth = mrb_test(value);
    job->text = tb_script_debug_inspect(mrb, value);
    return mrb_nil_value();
}

/* Compiles a block of `expression` with these parameters, and runs it when
 * the job says so. OK; SYNTAX_ERROR with the job's message; RAISED with
 * what it raised, described, as the job's text. */
static tb_script_result tb_script_debug_job_run(tb_script_debugger *debugger,
                                                const char *parameters, const char *expression,
                                                tb_script_debug_job *job)
{
    mrb_state *mrb = debugger->script->mrb;
    tb_script_debug_hooks hooks = tb_script_debug_quiet(mrb);
    int arena = mrb_gc_arena_save(mrb);
    job->source = parameters == NULL || parameters[0] == '\0'
                      ? tb_fmt_string(NULL, "Proc.new do\n%s\nend", expression)
                      : tb_fmt_string(NULL, "Proc.new do |%s|\n%s\nend", parameters, expression);
    mrb_value exception = mrb_nil_value();
    bool returned = tb_script_debug_protect(mrb, tb_script_debug_job_body, job, &exception);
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
    tb_str_free(NULL, job->source);
    job->source = NULL;
    tb_script_result result = TB_SCRIPT_OK;
    if (job->syntax_error)
    {
        result = TB_SCRIPT_SYNTAX_ERROR;
    }
    else if (!returned)
    {
        tb_str_free(NULL, job->text);
        job->text = tb_script_debug_describe(mrb, exception);
        result = TB_SCRIPT_RAISED;
    }
    mrb_gc_arena_restore(mrb, arena);
    tb_script_debug_loud(mrb, hooks);
    return result;
}

static void tb_script_debug_job_release(tb_script_debug_job *job)
{
    tb_str_free(NULL, job->message);
    tb_str_free(NULL, job->text);
    job->message = NULL;
    job->text = NULL;
}

/* Records a syntax error of the debugger's Ruby as the state's last error. */
static tb_script_result tb_script_debug_syntax_error(tb_script_debugger *debugger,
                                                     const tb_script_debug_job *job)
{
    return tb_script_fail(debugger->script, TB_SCRIPT_SYNTAX_ERROR, "SyntaxError", job->message,
                          TB_SCRIPT_DEBUG_FILE, job->line, "");
}

/* Evaluates Ruby in a frame, with its self and its locals. */
static tb_script_result tb_script_debug_evaluate_in(tb_script_debugger *debugger, size_t index,
                                                    const char *expression,
                                                    tb_script_debug_job *job)
{
    mrb_state *mrb = debugger->script->mrb;
    const mrb_callinfo *ci = tb_script_debug_ci(mrb, index);
    tb_script_debug_locals locals = tb_script_debug_locals_of(mrb, ci, NULL);
    job->run = true;
    job->self = ci->stack[0];
    job->values = locals.values;
    job->count = locals.count;
    tb_script_result result = tb_script_debug_job_run(debugger, locals.parameters, expression, job);
    tb_script_debug_locals_release(&locals);
    return result;
}

/* Whether a condition holds in the innermost frame; one that does not
 * compile, or raises, holds, so the stop shows it. */
static bool tb_script_debug_holds(tb_script_debugger *debugger, const char *condition)
{
    if (condition == NULL)
    {
        return true;
    }
    tb_script_debug_job job = {0};
    tb_script_result result = tb_script_debug_evaluate_in(debugger, 0, condition, &job);
    bool holds = result != TB_SCRIPT_OK || job.truth;
    tb_script_debug_job_release(&job);
    return holds;
}

static mrb_value tb_script_debug_yield_body(mrb_state *mrb, void *userdata)
{
    tb_script_debug_text *job = (tb_script_debug_text *)userdata;
    mrb_value value =
        mrb_yield_with_class(mrb, job->value, 0, NULL, mrb_top_self(mrb), mrb->object_class);
    job->text = tb_script_debug_inspect(mrb, value);
    return mrb_nil_value();
}

/* A watch's value now, owned, evaluated against the top level's self; what
 * it raised, when it raised, so a watch sees that change too. */
static char *tb_script_debug_watch_value(tb_script_debugger *debugger, const tb_script_point *point)
{
    mrb_state *mrb = debugger->script->mrb;
    tb_script_debug_hooks hooks = tb_script_debug_quiet(mrb);
    int arena = mrb_gc_arena_save(mrb);
    tb_script_debug_text job = {point->proc, NULL};
    mrb_value exception = mrb_nil_value();
    char *value = NULL;
    if (tb_script_debug_protect(mrb, tb_script_debug_yield_body, &job, &exception) &&
        job.text != NULL)
    {
        value = job.text;
    }
    else
    {
        tb_str_free(NULL, job.text);
        char *why = tb_script_debug_describe(mrb, exception);
        value = tb_fmt_string(NULL, "raised %s", why);
        tb_str_free(NULL, why);
    }
    mrb_gc_arena_restore(mrb, arena);
    tb_script_debug_loud(mrb, hooks);
    return value;
}

/* ---------------------------------------------------------------------------
 * Points.
 * ------------------------------------------------------------------------- */

static tb_script_point *tb_script_debug_point_add(tb_script_debugger *debugger,
                                                  tb_script_point_kind kind)
{
    if (debugger->point_count == debugger->point_capacity)
    {
        size_t capacity = debugger->point_capacity == 0 ? 8 : debugger->point_capacity * 2;
        debugger->points = (tb_script_point *)tb_realloc_array(debugger->points, capacity,
                                                               sizeof(tb_script_point));
        debugger->point_capacity = capacity;
    }
    tb_script_point *point = &debugger->points[debugger->point_count];
    debugger->point_count += 1;
    *point = TB_LITERAL(tb_script_point){0};
    point->id = debugger->next_id;
    point->kind = kind;
    point->proc = mrb_nil_value();
    debugger->next_id += 1;
    return point;
}

static void tb_script_debug_point_release(mrb_state *mrb, tb_script_point *point)
{
    if (point->kind == TB_SCRIPT_POINT_WATCH && !mrb_nil_p(point->proc))
    {
        mrb_gc_unregister(mrb, point->proc);
    }
    tb_str_free(NULL, point->file);
    tb_str_free(NULL, point->method);
    tb_str_free(NULL, point->condition);
    tb_str_free(NULL, point->expression);
    tb_str_free(NULL, point->seen);
    *point = TB_LITERAL(tb_script_point){0};
}

/* Whether a file a breakpoint names is this one: its VFS name, or its end
 * after a slash. */
static bool tb_script_debug_file_matches(const char *file, const char *wanted)
{
    if (tb_str_equal(file, wanted))
    {
        return true;
    }
    size_t file_length = tb_str_length(file);
    size_t wanted_length = tb_str_length(wanted);
    if (wanted_length >= file_length || !tb_str_ends_with(file, wanted))
    {
        return false;
    }
    return file[file_length - wanted_length - 1] == '/';
}

/* The part of "Ship#fire" or "Ship.make" after its class. */
static const char *tb_script_debug_bare_method(const char *method)
{
    const char *bare = method;
    for (const char *each = method; *each != '\0'; each++)
    {
        if (*each == '#' || *each == '.')
        {
            bare = each + 1;
        }
    }
    return bare;
}

static bool tb_script_debug_qualified_p(const char *method)
{
    return tb_script_debug_bare_method(method) != method;
}

/* The ID of a method breakpoint the method just entered hits, or 0. */
static int tb_script_debug_method_hit(tb_script_debugger *debugger, const mrb_callinfo *ci)
{
    bool any = false;
    for (size_t index = 0; index < debugger->point_count; index++)
    {
        any = any || debugger->points[index].kind == TB_SCRIPT_POINT_METHOD;
    }
    if (!any)
    {
        return 0;
    }
    char *name = tb_script_debug_method(debugger->script->mrb, ci);
    int hit = 0;
    for (size_t index = 0; index < debugger->point_count && hit == 0; index++)
    {
        const tb_script_point *point = &debugger->points[index];
        if (point->kind != TB_SCRIPT_POINT_METHOD)
        {
            continue;
        }
        const char *compared =
            tb_script_debug_qualified_p(point->method) ? name : tb_script_debug_bare_method(name);
        if (tb_str_equal(compared, point->method) &&
            tb_script_debug_holds(debugger, point->condition))
        {
            hit = point->id;
        }
    }
    tb_str_free(NULL, name);
    return hit;
}

/* The ID of a line breakpoint this line hits, or 0. */
static int tb_script_debug_line_hit(tb_script_debugger *debugger, const char *file, int32_t line)
{
    for (size_t index = 0; index < debugger->point_count; index++)
    {
        const tb_script_point *point = &debugger->points[index];
        bool here = point->kind == TB_SCRIPT_POINT_LINE && point->line == line &&
                    tb_script_debug_file_matches(file, point->file);
        if (here && tb_script_debug_holds(debugger, point->condition))
        {
            return point->id;
        }
    }
    return 0;
}

/* The ID of a watch whose value changed, or 0; its old and new values,
 * owned, through `detail`. */
static int tb_script_debug_watch_hit(tb_script_debugger *debugger, char **detail)
{
    for (size_t index = 0; index < debugger->point_count; index++)
    {
        tb_script_point *point = &debugger->points[index];
        if (point->kind != TB_SCRIPT_POINT_WATCH)
        {
            continue;
        }
        char *value = tb_script_debug_watch_value(debugger, point);
        if (tb_str_equal(value, point->seen))
        {
            tb_str_free(NULL, value);
            continue;
        }
        *detail = tb_fmt_string(NULL, "%s -> %s", point->seen, value);
        tb_str_free(NULL, point->seen);
        point->seen = value;
        return point->id;
    }
    return 0;
}

/* ---------------------------------------------------------------------------
 * Stopping.
 * ------------------------------------------------------------------------- */

/* Whether a step, a next or a finish ends at this new line. */
static bool tb_script_debug_step_ends(const tb_script_debugger *debugger, const mrb_state *mrb,
                                      const mrb_irep *irep, int32_t line, ptrdiff_t depth)
{
    bool same_context = mrb->c == debugger->from_context;
    switch (debugger->mode)
    {
    case TB_SCRIPT_RESUME_CONTINUE:
        return false;
    case TB_SCRIPT_RESUME_STEP:
        return true;
    case TB_SCRIPT_RESUME_NEXT: {
        bool elsewhere = irep != debugger->from_irep || line != debugger->from_line;
        bool out = depth < debugger->from_depth;
        bool on = depth == debugger->from_depth && elsewhere;
        return same_context && (out || on);
    }
    case TB_SCRIPT_RESUME_FINISH:
        return same_context && depth < debugger->from_depth;
    }
    return false;
}

/* Remembers where execution goes on from: the stop's innermost frame of Ruby. */
static void tb_script_debug_note_position(tb_script_debugger *debugger)
{
    mrb_state *mrb = debugger->script->mrb;
    size_t index = tb_script_debug_first_ruby(mrb);
    const mrb_callinfo *ci = tb_script_debug_ci(mrb, index);
    debugger->from_context = mrb->c;
    debugger->from_depth = (mrb->c->ci - mrb->c->cibase) - (ptrdiff_t)index;
    debugger->from_irep = NULL;
    debugger->from_line = 0;
    if (tb_script_debug_ruby_p(ci) && ci->proc->body.irep->debug_info != NULL)
    {
        mrb_irep *irep = ci->proc->body.irep;
        debugger->from_irep = irep;
        debugger->from_line =
            mrb_debug_get_line(mrb, irep, tb_script_debug_offset(debugger, ci, index));
    }
}

/* Stops: tells the attachment, and learns how to go on. `detail` is owned,
 * or NULL. An exception in flight is set aside while the debugger runs Ruby
 * of its own, and raised on after. */
static void tb_script_debug_stop(tb_script_debugger *debugger, tb_script_stop_reason reason, int id,
                                 char *detail, bool exact_top)
{
    mrb_state *mrb = debugger->script->mrb;
    tb_script_debug_hooks hooks = tb_script_debug_quiet(mrb);
    int arena = mrb_gc_arena_save(mrb);
    struct RObject *exception = mrb->exc;
    if (exception != NULL)
    {
        mrb_gc_register(mrb, mrb_obj_value(exception));
    }
    mrb->exc = NULL;
    if (reason == TB_SCRIPT_STOP_EXCEPTION && exception != NULL)
    {
        tb_str_free(NULL, detail);
        detail = tb_script_debug_describe(mrb, mrb_obj_value(exception));
    }
    debugger->stopped = true;
    debugger->exact_top = exact_top;
    debugger->selected = tb_script_debug_first_ruby(mrb);
    tb_script_frame where = {0};
    tb_script_debug_frame_fill(debugger, debugger->selected, &where);
    tb_script_stop stop = TB_ZERO;
    stop.reason = reason;
    stop.breakpoint = id;
    stop.file = where.file;
    stop.line = where.line;
    stop.method = where.method;
    stop.detail = detail == NULL ? "" : tb_script_debug_keep(debugger, detail);
    tb_script_resume resume = debugger->config.stopped(debugger->config.context, debugger, &stop);
    tb_script_debug_note_position(debugger);
    debugger->mode = resume;
    tb_script_debug_forget(debugger);
    debugger->stopped = false;
    debugger->exact_top = false;
    debugger->selected = 0;
    mrb->exc = exception;
    if (exception != NULL)
    {
        mrb_gc_unregister(mrb, mrb_obj_value(exception));
    }
    mrb_gc_arena_restore(mrb, arena);
    tb_script_debug_loud(mrb, hooks);
}

/* The VM's code fetch hook: before each instruction. Breakpoints, steps and
 * watches are asked once a line, as execution reaches a new one; a method
 * breakpoint, at the method's first instruction. */
static void tb_script_debug_on_fetch(mrb_state *mrb, mrb_irep *irep, const mrb_code *pc,
                                     mrb_value *regs)
{
    (void)regs;
    tb_script *script = (tb_script *)mrb->ud;
    tb_script_debugger *debugger = script->debugger;
    if (debugger == NULL || debugger->stopped || irep->debug_info == NULL)
    {
        return;
    }
    uint32_t offset = (uint32_t)(pc - irep->iseq);
    int32_t line = mrb_debug_get_line(mrb, irep, offset);
    if (line < 1)
    {
        return;
    }
    const mrb_callinfo *ci = mrb->c->ci;
    ptrdiff_t depth = ci - mrb->c->cibase;
    bool moved = irep != debugger->last_irep || line != debugger->last_line ||
                 depth != debugger->last_depth || mrb->c != debugger->last_context;
    debugger->last_irep = irep;
    debugger->last_line = line;
    debugger->last_depth = depth;
    debugger->last_context = mrb->c;
    bool entered = offset == 0 && ci->proc != NULL && MRB_PROC_SCOPE_P(ci->proc) && ci->mid != 0;
    if (entered)
    {
        int id = tb_script_debug_method_hit(debugger, ci);
        if (id != 0)
        {
            tb_script_debug_stop(debugger, TB_SCRIPT_STOP_BREAKPOINT, id, NULL, true);
            return;
        }
    }
    if (!moved)
    {
        return;
    }
    debugger->reported = NULL;
    if (tb_script_debug_step_ends(debugger, mrb, irep, line, depth))
    {
        tb_script_debug_stop(debugger, TB_SCRIPT_STOP_STEP, 0, NULL, true);
        return;
    }
    const char *file = mrb_debug_get_filename(mrb, irep, offset);
    int id = tb_script_debug_line_hit(debugger, file == NULL ? "" : file, line);
    if (id != 0)
    {
        tb_script_debug_stop(debugger, TB_SCRIPT_STOP_BREAKPOINT, id, NULL, true);
        return;
    }
    char *detail = NULL;
    id = tb_script_debug_watch_hit(debugger, &detail);
    if (id != 0)
    {
        tb_script_debug_stop(debugger, TB_SCRIPT_STOP_WATCH, id, detail, true);
    }
}

/* The VM's raise hook: as an exception begins to unwind. The VM raises it
 * again in each loop it unwinds through, and it is stopped for once. The
 * runtime's own stack and memory errors are not stopped for: no Ruby can run
 * to look at them. */
static void tb_script_debug_on_raise(mrb_state *mrb)
{
    tb_script *script = (tb_script *)mrb->ud;
    tb_script_debugger *debugger = script->debugger;
    bool wanted = debugger != NULL && !debugger->stopped && debugger->config.break_on_raise;
    if (!wanted || mrb->exc == NULL || mrb->exc == debugger->reported)
    {
        return;
    }
    if (mrb->exc == mrb->stack_err || mrb->exc == mrb->nomem_err)
    {
        return;
    }
    debugger->reported = mrb->exc;
    tb_script_debug_stop(debugger, TB_SCRIPT_STOP_EXCEPTION, 0, NULL, false);
}

/* ---------------------------------------------------------------------------
 * Variables.
 * ------------------------------------------------------------------------- */

typedef struct tb_script_debug_ivars
{
    mrb_value self;
    tb_script_debug_list *list;
} tb_script_debug_ivars;

static mrb_value tb_script_debug_ivars_body(mrb_state *mrb, void *userdata)
{
    tb_script_debug_ivars *job = (tb_script_debug_ivars *)userdata;
    mrb_value names = mrb_obj_instance_variables(mrb, job->self);
    for (mrb_int index = 0; index < RARRAY_LEN(names); index++)
    {
        mrb_sym symbol = mrb_symbol(RARRAY_PTR(names)[index]);
        mrb_int length = 0;
        const char *name = mrb_sym_name_len(mrb, symbol, &length);
        char *copy = tb_script_copy(name, (size_t)length);
        mrb_value value = mrb_iv_get(mrb, job->self, symbol);
        tb_script_debug_list_push(job->list, copy, tb_script_debug_inspect(mrb, value));
    }
    tb_script_debug_list_sort(job->list);
    return mrb_nil_value();
}

static const tb_script_debug_list *tb_script_debug_variables(tb_script_debugger *debugger,
                                                             tb_script_variables which)
{
    tb_script_debug_list *list = &debugger->variables[which];
    if (list->made)
    {
        return list;
    }
    list->made = true;
    mrb_state *mrb = debugger->script->mrb;
    const mrb_callinfo *ci = tb_script_debug_ci(mrb, debugger->selected);
    switch (which)
    {
    case TB_SCRIPT_LOCALS: {
        tb_script_debug_locals locals = tb_script_debug_locals_of(mrb, ci, list);
        tb_script_debug_locals_release(&locals);
        break;
    }
    case TB_SCRIPT_INSTANCE_VARIABLES: {
        int arena = mrb_gc_arena_save(mrb);
        tb_script_debug_ivars job = {ci->stack[0], list};
        (void)tb_script_debug_protect(mrb, tb_script_debug_ivars_body, &job, NULL);
        mrb_gc_arena_restore(mrb, arena);
        break;
    }
    }
    return list;
}

/* ---------------------------------------------------------------------------
 * The interface.
 * ------------------------------------------------------------------------- */

bool tb_script_debugger_available(void)
{
    return true;
}

tb_script_result tb_script_debugger_attach(tb_script *script,
                                           const tb_script_debugger_config *config,
                                           tb_script_debugger **debugger)
{
    TB_ASSERT(script != NULL && config != NULL && debugger != NULL);
    *debugger = NULL;
    tb_script_clear_error(script);
    if (config->stopped == NULL)
    {
        return tb_script_fail(script, TB_SCRIPT_INVALID, "ArgumentError",
                              "a debugger needs a function to call when execution stops", "", 0,
                              "");
    }
    if (script->debugger != NULL)
    {
        return tb_script_fail(script, TB_SCRIPT_INVALID, "ArgumentError",
                              "a debugger is attached to this state already", "", 0, "");
    }
    tb_script_debugger *made = TB_NEW(tb_script_debugger);
    made->script = script;
    made->config = *config;
    made->next_id = 1;
    made->mode = TB_SCRIPT_RESUME_CONTINUE;
    made->last_line = -1;
    script->debugger = made;
    script->mrb->code_fetch_hook = tb_script_debug_on_fetch;
    script->mrb->raise_hook = tb_script_debug_on_raise;
    *debugger = made;
    return TB_SCRIPT_OK;
}

void tb_script_debugger_detach(tb_script_debugger *debugger)
{
    if (debugger == NULL)
    {
        return;
    }
    TB_ASSERT(!debugger->stopped && "a debugger is detached from outside its stop");
    mrb_state *mrb = debugger->script->mrb;
    for (size_t index = 0; index < debugger->point_count; index++)
    {
        tb_script_debug_point_release(mrb, &debugger->points[index]);
    }
    tb_free(debugger->points);
    tb_script_debug_forget(debugger);
    tb_free(debugger->kept);
    mrb->code_fetch_hook = NULL;
    mrb->raise_hook = NULL;
    debugger->script->debugger = NULL;
    tb_free(debugger);
}

/* Records a condition's syntax error; OK for none, or for no condition. */
static tb_script_result tb_script_debug_check(tb_script_debugger *debugger, const char *condition)
{
    if (condition == NULL)
    {
        return TB_SCRIPT_OK;
    }
    tb_script_debug_job job = {0};
    tb_script_result result = tb_script_debug_job_run(debugger, NULL, condition, &job);
    if (result == TB_SCRIPT_SYNTAX_ERROR)
    {
        (void)tb_script_debug_syntax_error(debugger, &job);
    }
    tb_script_debug_job_release(&job);
    return result == TB_SCRIPT_SYNTAX_ERROR ? TB_SCRIPT_SYNTAX_ERROR : TB_SCRIPT_OK;
}

tb_script_result tb_script_debugger_break_line(tb_script_debugger *debugger, const char *file,
                                               int32_t line, const char *condition, int *id)
{
    TB_ASSERT(debugger != NULL && file != NULL && id != NULL);
    *id = 0;
    tb_script_clear_error(debugger->script);
    if (line < 1 || file[0] == '\0')
    {
        return tb_script_fail(debugger->script, TB_SCRIPT_INVALID, "ArgumentError",
                              "a line breakpoint needs a file and a line from 1", "", 0, "");
    }
    tb_script_result checked = tb_script_debug_check(debugger, condition);
    if (checked != TB_SCRIPT_OK)
    {
        return checked;
    }
    tb_script_point *point = tb_script_debug_point_add(debugger, TB_SCRIPT_POINT_LINE);
    point->file = tb_str_dup(NULL, file);
    point->line = line;
    point->condition = condition == NULL ? NULL : tb_str_dup(NULL, condition);
    *id = point->id;
    return TB_SCRIPT_OK;
}

tb_script_result tb_script_debugger_break_method(tb_script_debugger *debugger, const char *method,
                                                 const char *condition, int *id)
{
    TB_ASSERT(debugger != NULL && method != NULL && id != NULL);
    *id = 0;
    tb_script_clear_error(debugger->script);
    if (tb_script_debug_bare_method(method)[0] == '\0')
    {
        return tb_script_fail(debugger->script, TB_SCRIPT_INVALID, "ArgumentError",
                              "a method breakpoint needs a method's name", "", 0, "");
    }
    tb_script_result checked = tb_script_debug_check(debugger, condition);
    if (checked != TB_SCRIPT_OK)
    {
        return checked;
    }
    tb_script_point *point = tb_script_debug_point_add(debugger, TB_SCRIPT_POINT_METHOD);
    point->method = tb_str_dup(NULL, method);
    point->condition = condition == NULL ? NULL : tb_str_dup(NULL, condition);
    *id = point->id;
    return TB_SCRIPT_OK;
}

tb_script_result tb_script_debugger_watch(tb_script_debugger *debugger, const char *expression,
                                          int *id)
{
    TB_ASSERT(debugger != NULL && expression != NULL && id != NULL);
    *id = 0;
    tb_script_clear_error(debugger->script);
    tb_script_debug_job job = {0};
    job.keep = true;
    job.proc = mrb_nil_value();
    tb_script_result result = tb_script_debug_job_run(debugger, NULL, expression, &job);
    if (result == TB_SCRIPT_SYNTAX_ERROR)
    {
        (void)tb_script_debug_syntax_error(debugger, &job);
    }
    if (result == TB_SCRIPT_RAISED)
    {
        (void)tb_script_fail(debugger->script, TB_SCRIPT_RAISED, "RuntimeError", job.text,
                             TB_SCRIPT_DEBUG_FILE, 0, "");
    }
    if (result != TB_SCRIPT_OK && !mrb_nil_p(job.proc))
    {
        mrb_gc_unregister(debugger->script->mrb, job.proc);
    }
    tb_script_debug_job_release(&job);
    if (result != TB_SCRIPT_OK)
    {
        return result;
    }
    tb_script_point *point = tb_script_debug_point_add(debugger, TB_SCRIPT_POINT_WATCH);
    point->expression = tb_str_dup(NULL, expression);
    point->proc = job.proc;
    point->seen = tb_script_debug_watch_value(debugger, point);
    *id = point->id;
    return TB_SCRIPT_OK;
}

bool tb_script_debugger_delete(tb_script_debugger *debugger, int id)
{
    TB_ASSERT(debugger != NULL);
    for (size_t index = 0; index < debugger->point_count; index++)
    {
        if (debugger->points[index].id != id)
        {
            continue;
        }
        tb_script_debug_point_release(debugger->script->mrb, &debugger->points[index]);
        for (size_t after = index + 1; after < debugger->point_count; after++)
        {
            debugger->points[after - 1] = debugger->points[after];
        }
        debugger->point_count -= 1;
        return true;
    }
    return false;
}

size_t tb_script_debugger_frame_count(const tb_script_debugger *debugger)
{
    TB_ASSERT(debugger != NULL && debugger->stopped);
    return tb_script_debug_frame_total(debugger->script->mrb);
}

void tb_script_debugger_frame(tb_script_debugger *debugger, size_t index, tb_script_frame *frame)
{
    TB_ASSERT(debugger != NULL && frame != NULL && debugger->stopped);
    TB_ASSERT(index < tb_script_debug_frame_total(debugger->script->mrb));
    tb_script_debug_frame_fill(debugger, index, frame);
}

bool tb_script_debugger_select(tb_script_debugger *debugger, size_t index)
{
    TB_ASSERT(debugger != NULL && debugger->stopped);
    mrb_state *mrb = debugger->script->mrb;
    if (index >= tb_script_debug_frame_total(mrb) ||
        !tb_script_debug_ruby_p(tb_script_debug_ci(mrb, index)))
    {
        return false;
    }
    debugger->selected = index;
    tb_script_debug_list_release(&debugger->variables[TB_SCRIPT_LOCALS]);
    tb_script_debug_list_release(&debugger->variables[TB_SCRIPT_INSTANCE_VARIABLES]);
    return true;
}

size_t tb_script_debugger_variable_count(tb_script_debugger *debugger, tb_script_variables which)
{
    TB_ASSERT(debugger != NULL && debugger->stopped);
    return tb_script_debug_variables(debugger, which)->count;
}

void tb_script_debugger_variable(tb_script_debugger *debugger, tb_script_variables which,
                                 size_t index, const char **name, const char **value)
{
    TB_ASSERT(debugger != NULL && name != NULL && value != NULL && debugger->stopped);
    const tb_script_debug_list *list = tb_script_debug_variables(debugger, which);
    TB_ASSERT(index < list->count);
    *name = list->names[index];
    *value = list->values[index];
}

tb_script_result tb_script_debugger_evaluate(tb_script_debugger *debugger, const char *expression,
                                             const char **value)
{
    TB_ASSERT(debugger != NULL && expression != NULL && value != NULL && debugger->stopped);
    tb_script_debug_job job = {0};
    tb_script_result result =
        tb_script_debug_evaluate_in(debugger, debugger->selected, expression, &job);
    char *text = NULL;
    switch (result)
    {
    case TB_SCRIPT_SYNTAX_ERROR:
        text = tb_fmt_string(NULL, "SyntaxError: %s", job.message);
        break;
    case TB_SCRIPT_OK:
    case TB_SCRIPT_RAISED:
    case TB_SCRIPT_NOT_FOUND:
    case TB_SCRIPT_INPUT_FAILED:
    case TB_SCRIPT_INVALID:
    case TB_SCRIPT_NO_MEMORY:
    case TB_SCRIPT_LIMIT:
    case TB_SCRIPT_UNAVAILABLE:
    case TB_SCRIPT_DUPLICATE:
    case TB_SCRIPT_IN_USE:
        text = job.text;
        job.text = NULL;
        break;
    }
    *value = tb_script_debug_keep(debugger, text == NULL ? tb_str_dup(NULL, "") : text);
    tb_script_debug_job_release(&job);
    return result;
}

#endif
