/* Badger::Log (badger/log.h, docs/logging.md, decision 0020): the engine's
 * loggers, levels and handlers, written in C as decision 0007 has the Ruby
 * API. Each method converts its arguments, calls the C function it is named
 * for, and converts the result. An invalid argument raises
 * Badger::Log::Error; a handler that fails to write or flush does not, since
 * logging reports that failure and carries on (decision 0020). */
#include "badger/log.h"

#include "script_internal.h"

#include "badger/assert.h"
#include "badger/str.h"

#include <mruby.h>
#include <mruby/class.h>
#include <mruby/data.h>
#include <mruby/debug.h>
#include <mruby/error.h>
#include <mruby/proc.h>
#include <mruby/string.h>

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

/* A logger lives until tb_log_shutdown(), which a program calls only once
 * its script states are gone: its wrapper owns nothing. */
static const mrb_data_type tb_script_log_type = {"Badger::Log", NULL};

/* A handler's wrapper holds one reference to it, dropped when the wrapper
 * is collected; a logger it is attached to holds another. */
static void tb_script_handler_release(mrb_state *mrb, void *handler)
{
    (void)mrb;
    (void)tb_log_handler_release(handler);
}

static const mrb_data_type tb_script_log_handler_type = {"Badger::Log::Handler",
                                                         tb_script_handler_release};

static struct RClass *tb_script_log_class(mrb_state *mrb)
{
    return mrb_class_get_under(mrb, mrb_module_get(mrb, "Badger"), "Log");
}

static struct RClass *tb_script_log_error_class(mrb_state *mrb)
{
    return mrb_class_get_under(mrb, tb_script_log_class(mrb), "Error");
}

/* Raises Badger::Log::Error for a result that is not OK, naming what failed. */
static void tb_script_log_check(mrb_state *mrb, tb_log_result result, const char *doing)
{
    if (result == TB_LOG_OK)
    {
        return;
    }
    mrb_raisef(mrb, tb_script_log_error_class(mrb), "%s: %s", doing, tb_log_result_name(result));
}

static tb_log *tb_script_log_of(mrb_state *mrb, mrb_value self)
{
    return mrb_data_get_ptr(mrb, self, &tb_script_log_type);
}

static tb_log_handler *tb_script_handler_of(mrb_state *mrb, mrb_value value)
{
    tb_log_handler *const handler = mrb_data_get_ptr(mrb, value, &tb_script_log_handler_type);
    if (handler == NULL)
    {
        mrb_raise(mrb, E_TYPE_ERROR, "a Badger::Log::Handler is required");
    }
    return handler;
}

/* ---------------------------------------------------------------------------
 * Levels: a Symbol for a registered name, lower case, or an Integer.
 * ------------------------------------------------------------------------- */

#define TB_SCRIPT_LEVEL_NOTSET "notset"
#define TB_SCRIPT_LEVEL_OFF "off"

static tb_log_level tb_script_level_from(mrb_state *mrb, mrb_value value)
{
    char name[TB_LOG_LEVEL_NAME_MOST + 1] = {0};
    mrb_int length = 0;
    const char *text = NULL;
    tb_log_level level = TB_LOG_NOTSET;
    if (mrb_integer_p(value))
    {
        const mrb_int number = mrb_integer(value);
        if (number < 0 || number > TB_LOG_OFF)
        {
            mrb_raisef(mrb, tb_script_log_error_class(mrb), "%i is no level", number);
        }
        return (tb_log_level)number;
    }
    if (!mrb_symbol_p(value))
    {
        mrb_raise(mrb, E_TYPE_ERROR, "a level is a Symbol or an Integer");
    }
    text = mrb_sym_name_len(mrb, mrb_symbol(value), &length);
    if (tb_str_equal(text, TB_SCRIPT_LEVEL_NOTSET))
    {
        return TB_LOG_NOTSET;
    }
    if (tb_str_equal(text, TB_SCRIPT_LEVEL_OFF))
    {
        return TB_LOG_OFF;
    }
    if (length > TB_LOG_LEVEL_NAME_MOST)
    {
        mrb_raisef(mrb, tb_script_log_error_class(mrb), "no level is named %v", value);
    }
    /* The registry's names are upper case, as Python's are; Ruby's symbols lower. */
    for (mrb_int index = 0; index < length; index++)
    {
        const char letter = text[index];
        name[index] = letter >= 'a' && letter <= 'z' ? (char)(letter - 'a' + 'A') : letter;
    }
    if (!tb_log_level_named(name, &level))
    {
        mrb_raisef(mrb, tb_script_log_error_class(mrb), "no level is named %v", value);
    }
    return level;
}

static mrb_value tb_script_level_to(mrb_state *mrb, tb_log_level level)
{
    char name[TB_LOG_LEVEL_NAME_MOST + 1] = {0};
    const char *registered = NULL;
    size_t length = {0};
    if (level == TB_LOG_NOTSET)
    {
        return mrb_symbol_value(mrb_intern_lit(mrb, TB_SCRIPT_LEVEL_NOTSET));
    }
    if (level == TB_LOG_OFF)
    {
        return mrb_symbol_value(mrb_intern_lit(mrb, TB_SCRIPT_LEVEL_OFF));
    }
    registered = tb_log_level_name(level);
    if (registered == NULL)
    {
        return mrb_int_value(mrb, level);
    }
    length = tb_str_length(registered);
    for (size_t index = 0; index < length; index++)
    {
        const char letter = registered[index];
        name[index] = letter >= 'A' && letter <= 'Z' ? (char)(letter - 'A' + 'a') : letter;
    }
    return mrb_symbol_value(mrb_intern(mrb, name, length));
}

/* ---------------------------------------------------------------------------
 * Badger::Log: the class's own methods.
 * ------------------------------------------------------------------------- */

static mrb_value tb_script_log_wrap(mrb_state *mrb, tb_log *log)
{
    return mrb_obj_value(
        mrb_data_object_alloc(mrb, tb_script_log_class(mrb), log, &tb_script_log_type));
}

/* Badger::Log.get(name): tb_log_get. */
static mrb_value tb_script_log_get(mrb_state *mrb, mrb_value self)
{
    const char *name = NULL;
    tb_log *log = NULL;
    (void)self;
    mrb_get_args(mrb, "z", &name);
    log = tb_log_get(name);
    if (log == NULL)
    {
        mrb_raisef(mrb, tb_script_log_error_class(mrb), "\"%s\" is no logger's name", name);
    }
    return tb_script_log_wrap(mrb, log);
}

/* Badger::Log.add_level(level, name): tb_log_add_level, with a lower-case Symbol. */
static mrb_value tb_script_log_add_level(mrb_state *mrb, mrb_value self)
{
    char upper[TB_LOG_LEVEL_NAME_MOST + 2] = {0};
    mrb_int level = 0;
    mrb_sym name = 0;
    mrb_int length = 0;
    const char *text = NULL;
    (void)self;
    mrb_get_args(mrb, "in", &level, &name);
    text = mrb_sym_name_len(mrb, name, &length);
    /* A name that is too long is passed on, cut one byte past the most, so
     * that the registry refuses it. */
    for (mrb_int index = 0; index < length && index <= TB_LOG_LEVEL_NAME_MOST; index++)
    {
        const char letter = text[index];
        upper[index] = letter >= 'a' && letter <= 'z' ? (char)(letter - 'a' + 'A') : letter;
    }
    if (level < 1 || level > TB_LOG_LEVEL_MOST || tb_str_equal(text, TB_SCRIPT_LEVEL_NOTSET) ||
        tb_str_equal(text, TB_SCRIPT_LEVEL_OFF))
    {
        mrb_raisef(mrb, tb_script_log_error_class(mrb), "level %i cannot be named %n", level, name);
    }
    tb_script_log_check(mrb, tb_log_add_level((tb_log_level)level, upper), "add_level");
    return mrb_symbol_value(name);
}

/* ---------------------------------------------------------------------------
 * A logger's methods.
 * ------------------------------------------------------------------------- */

/* The file and line of the Ruby code that called the method running now. */
static void tb_script_log_caller(mrb_state *mrb, const char **file, int *line)
{
    const mrb_callinfo *const ci = mrb->c->ci;
    const mrb_callinfo *caller = NULL;
    mrb_irep *irep = NULL;
    uint32_t pc = {0};
    *file = NULL;
    *line = 0;
    if (ci <= mrb->c->cibase)
    {
        return;
    }
    caller = ci - 1;
    if (caller->proc == NULL || MRB_PROC_CFUNC_P(caller->proc) || caller->pc == NULL)
    {
        return;
    }
    irep = caller->proc->body.irep;
    pc = (uint32_t)(caller->pc - irep->iseq);
    pc = pc > 0 ? pc - 1 : 0;
    *file = mrb_debug_get_filename(mrb, irep, pc);
    *line = (int)mrb_debug_get_line(mrb, irep, pc);
    if (*line < 0)
    {
        *line = 0;
    }
}

/* Writes a message at a level, with the caller's file and line. A filtered
 * record is no failure, and neither is a handler that failed to write it:
 * the C API counted and reported that, and the script carries on. */
static mrb_value tb_script_log_write(mrb_state *mrb, mrb_value self, tb_log_level level,
                                     mrb_value message)
{
    tb_log *const log = tb_script_log_of(mrb, self);
    const char *file = NULL;
    int line = 0;
    tb_log_result result = TB_LOG_OK;
    if (!tb_log_is_enabled(log, level) && level >= 1 && level <= TB_LOG_LEVEL_MOST)
    {
        return mrb_nil_value();
    }
    tb_script_log_caller(mrb, &file, &line);
    result = tb_log_write(log, level, file, line, RSTRING_PTR(message),
                          (size_t)RSTRING_LEN(message), NULL, 0);
    if (result != TB_LOG_FILTERED && result != TB_LOG_IO)
    {
        tb_script_log_check(mrb, result, "log");
    }
    return mrb_nil_value();
}

static mrb_value tb_script_log_at(mrb_state *mrb, mrb_value self, tb_log_level level)
{
    mrb_value message = mrb_nil_value();
    mrb_get_args(mrb, "S", &message);
    return tb_script_log_write(mrb, self, level, message);
}

/* log.debug(message), log.info, log.warning, log.error: tb_log_debug and its peers. */
static mrb_value tb_script_log_debug(mrb_state *mrb, mrb_value self)
{
    return tb_script_log_at(mrb, self, TB_LOG_DEBUG);
}

static mrb_value tb_script_log_info(mrb_state *mrb, mrb_value self)
{
    return tb_script_log_at(mrb, self, TB_LOG_INFO);
}

static mrb_value tb_script_log_warning(mrb_state *mrb, mrb_value self)
{
    return tb_script_log_at(mrb, self, TB_LOG_WARNING);
}

static mrb_value tb_script_log_error(mrb_state *mrb, mrb_value self)
{
    return tb_script_log_at(mrb, self, TB_LOG_ERROR);
}

/* log.log(level, message): tb_log_log, at any level. */
static mrb_value tb_script_log_log(mrb_state *mrb, mrb_value self)
{
    mrb_value level = mrb_nil_value();
    mrb_value message = mrb_nil_value();
    mrb_get_args(mrb, "oS", &level, &message);
    return tb_script_log_write(mrb, self, tb_script_level_from(mrb, level), message);
}

/* log.name: tb_log_name. */
static mrb_value tb_script_log_name(mrb_state *mrb, mrb_value self)
{
    return mrb_str_new_cstr(mrb, tb_log_name(tb_script_log_of(mrb, self)));
}

/* log.level: tb_log_level_of. */
static mrb_value tb_script_log_level(mrb_state *mrb, mrb_value self)
{
    return tb_script_level_to(mrb, tb_log_level_of(tb_script_log_of(mrb, self)));
}

/* log.level = level: tb_log_set_level. */
static mrb_value tb_script_log_set_level(mrb_state *mrb, mrb_value self)
{
    mrb_value level = mrb_nil_value();
    mrb_get_args(mrb, "o", &level);
    tb_script_log_check(
        mrb, tb_log_set_level(tb_script_log_of(mrb, self), tb_script_level_from(mrb, level)),
        "level=");
    return level;
}

/* log.effective_level: tb_log_effective_level. */
static mrb_value tb_script_log_effective_level(mrb_state *mrb, mrb_value self)
{
    return tb_script_level_to(mrb, tb_log_effective_level(tb_script_log_of(mrb, self)));
}

/* log.enabled?(level): tb_log_is_enabled. */
static mrb_value tb_script_log_enabled(mrb_state *mrb, mrb_value self)
{
    mrb_value level = mrb_nil_value();
    mrb_get_args(mrb, "o", &level);
    return mrb_bool_value(
        tb_log_is_enabled(tb_script_log_of(mrb, self), tb_script_level_from(mrb, level)));
}

/* log.propagates?: tb_log_propagates. */
static mrb_value tb_script_log_propagates(mrb_state *mrb, mrb_value self)
{
    return mrb_bool_value(tb_log_propagates(tb_script_log_of(mrb, self)));
}

/* log.propagate = flag: tb_log_set_propagate. */
static mrb_value tb_script_log_set_propagate(mrb_state *mrb, mrb_value self)
{
    mrb_bool propagate = FALSE;
    mrb_get_args(mrb, "b", &propagate);
    tb_script_log_check(mrb, tb_log_set_propagate(tb_script_log_of(mrb, self), propagate),
                        "propagate=");
    return mrb_bool_value(propagate);
}

/* log.add_handler(handler): tb_log_add_handler. */
static mrb_value tb_script_log_add_handler(mrb_state *mrb, mrb_value self)
{
    mrb_value handler = mrb_nil_value();
    mrb_get_args(mrb, "o", &handler);
    tb_script_log_check(
        mrb, tb_log_add_handler(tb_script_log_of(mrb, self), tb_script_handler_of(mrb, handler)),
        "add_handler");
    return self;
}

/* log.remove_handler(handler): tb_log_remove_handler; a last flush that
 * fails as the handler is freed is counted, not raised, as handler.flush's
 * is. */
static mrb_value tb_script_log_remove_handler(mrb_state *mrb, mrb_value self)
{
    mrb_value handler = mrb_nil_value();
    mrb_get_args(mrb, "o", &handler);
    const tb_log_result result =
        tb_log_remove_handler(tb_script_log_of(mrb, self), tb_script_handler_of(mrb, handler));
    if (result != TB_LOG_IO)
    {
        tb_script_log_check(mrb, result, "remove_handler");
    }
    return self;
}

/* log.clear_handlers: tb_log_clear_handlers; a failed last flush is counted,
 * not raised. */
static mrb_value tb_script_log_clear_handlers(mrb_state *mrb, mrb_value self)
{
    const tb_log_result result = tb_log_clear_handlers(tb_script_log_of(mrb, self));
    if (result != TB_LOG_IO)
    {
        tb_script_log_check(mrb, result, "clear_handlers");
    }
    return self;
}

/* log.handler_count: tb_log_handler_count. */
static mrb_value tb_script_log_handler_count(mrb_state *mrb, mrb_value self)
{
    return mrb_int_value(mrb, (mrb_int)tb_log_handler_count(tb_script_log_of(mrb, self)));
}

/* ---------------------------------------------------------------------------
 * Badger::Log::Handler.
 * ------------------------------------------------------------------------- */

static mrb_value tb_script_handler_wrap(mrb_state *mrb, tb_log_handler *handler)
{
    struct RClass *const class_ = mrb_class_get_under(mrb, tb_script_log_class(mrb), "Handler");
    return mrb_obj_value(mrb_data_object_alloc(mrb, class_, handler, &tb_script_log_handler_type));
}

/* Badger::Log::Handler.console: tb_log_handler_create_console. */
static mrb_value tb_script_handler_console(mrb_state *mrb, mrb_value self)
{
    (void)self;
    return tb_script_handler_wrap(mrb, tb_log_handler_create_console());
}

/* Badger::Log::Handler.stderr: tb_log_handler_create_stderr. */
static mrb_value tb_script_handler_stderr(mrb_state *mrb, mrb_value self)
{
    (void)self;
    return tb_script_handler_wrap(mrb, tb_log_handler_create_stderr());
}

/* Badger::Log::Handler.stdout: tb_log_handler_create_stdout. */
static mrb_value tb_script_handler_stdout(mrb_state *mrb, mrb_value self)
{
    (void)self;
    return tb_script_handler_wrap(mrb, tb_log_handler_create_stdout());
}

/* handler.level: tb_log_handler_level. */
static mrb_value tb_script_handler_level(mrb_state *mrb, mrb_value self)
{
    return tb_script_level_to(mrb, tb_log_handler_level(tb_script_handler_of(mrb, self)));
}

/* handler.level = level: tb_log_handler_set_level. */
static mrb_value tb_script_handler_set_level(mrb_state *mrb, mrb_value self)
{
    mrb_value level = mrb_nil_value();
    mrb_get_args(mrb, "o", &level);
    tb_script_log_check(
        mrb,
        tb_log_handler_set_level(tb_script_handler_of(mrb, self), tb_script_level_from(mrb, level)),
        "level=");
    return level;
}

/* handler.format: tb_log_handler_format. */
static mrb_value tb_script_handler_format(mrb_state *mrb, mrb_value self)
{
    tb_log_handler *const handler = tb_script_handler_of(mrb, self);
    const size_t length = tb_log_handler_format(handler, NULL, 0);
    mrb_value format = mrb_str_new(mrb, NULL, (mrb_int)length);
    /* The String has room for its terminator past its length. */
    (void)tb_log_handler_format(handler, RSTRING_PTR(format), length + 1);
    return format;
}

/* handler.format = format: tb_log_handler_set_format. */
static mrb_value tb_script_handler_set_format(mrb_state *mrb, mrb_value self)
{
    const char *format = NULL;
    mrb_value given = mrb_nil_value();
    mrb_get_args(mrb, "S", &given);
    format = mrb_string_value_cstr(mrb, &given);
    tb_script_log_check(mrb, tb_log_handler_set_format(tb_script_handler_of(mrb, self), format),
                        "format=");
    return given;
}

/* handler.flush: tb_log_handler_flush; a failed flush is counted, not raised. */
static mrb_value tb_script_handler_flush(mrb_state *mrb, mrb_value self)
{
    const tb_log_result result = tb_log_handler_flush(tb_script_handler_of(mrb, self));
    if (result != TB_LOG_IO)
    {
        tb_script_log_check(mrb, result, "flush");
    }
    return self;
}

/* handler.failures: tb_log_handler_failures. */
static mrb_value tb_script_handler_failures(mrb_state *mrb, mrb_value self)
{
    return mrb_int_value(mrb, (mrb_int)tb_log_handler_failures(tb_script_handler_of(mrb, self)));
}

/* ---------------------------------------------------------------------------
 * Defining it.
 * ------------------------------------------------------------------------- */

static mrb_value tb_script_log_define_body(mrb_state *mrb, void *userdata)
{
    (void)userdata;
    struct RClass *badger = mrb_module_get(mrb, "Badger");
    struct RClass *error = mrb_class_get_under(mrb, badger, "Error");
    struct RClass *log = mrb_define_class_under(mrb, badger, "Log", mrb->object_class);
    MRB_SET_INSTANCE_TT(log, MRB_TT_CDATA);
    mrb_undef_class_method(mrb, log, "new");
    mrb_define_class_under(mrb, log, "Error", error);
    mrb_define_class_method(mrb, log, "get", tb_script_log_get, MRB_ARGS_REQ(1));
    mrb_define_class_method(mrb, log, "add_level", tb_script_log_add_level, MRB_ARGS_REQ(2));
    mrb_define_method(mrb, log, "debug", tb_script_log_debug, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, log, "info", tb_script_log_info, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, log, "warning", tb_script_log_warning, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, log, "error", tb_script_log_error, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, log, "log", tb_script_log_log, MRB_ARGS_REQ(2));
    mrb_define_method(mrb, log, "name", tb_script_log_name, MRB_ARGS_NONE());
    mrb_define_method(mrb, log, "level", tb_script_log_level, MRB_ARGS_NONE());
    mrb_define_method(mrb, log, "level=", tb_script_log_set_level, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, log, "effective_level", tb_script_log_effective_level, MRB_ARGS_NONE());
    mrb_define_method(mrb, log, "enabled?", tb_script_log_enabled, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, log, "propagates?", tb_script_log_propagates, MRB_ARGS_NONE());
    mrb_define_method(mrb, log, "propagate=", tb_script_log_set_propagate, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, log, "add_handler", tb_script_log_add_handler, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, log, "remove_handler", tb_script_log_remove_handler, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, log, "clear_handlers", tb_script_log_clear_handlers, MRB_ARGS_NONE());
    mrb_define_method(mrb, log, "handler_count", tb_script_log_handler_count, MRB_ARGS_NONE());
    struct RClass *handler = mrb_define_class_under(mrb, log, "Handler", mrb->object_class);
    MRB_SET_INSTANCE_TT(handler, MRB_TT_CDATA);
    mrb_undef_class_method(mrb, handler, "new");
    mrb_define_class_method(mrb, handler, "console", tb_script_handler_console, MRB_ARGS_NONE());
    mrb_define_class_method(mrb, handler, "stderr", tb_script_handler_stderr, MRB_ARGS_NONE());
    mrb_define_class_method(mrb, handler, "stdout", tb_script_handler_stdout, MRB_ARGS_NONE());
    mrb_define_method(mrb, handler, "level", tb_script_handler_level, MRB_ARGS_NONE());
    mrb_define_method(mrb, handler, "level=", tb_script_handler_set_level, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, handler, "format", tb_script_handler_format, MRB_ARGS_NONE());
    mrb_define_method(mrb, handler, "format=", tb_script_handler_set_format, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, handler, "flush", tb_script_handler_flush, MRB_ARGS_NONE());
    mrb_define_method(mrb, handler, "failures", tb_script_handler_failures, MRB_ARGS_NONE());
    return mrb_nil_value();
}

tb_script_result tb_script_log_define(tb_script *script)
{
    mrb_state *mrb = script->mrb;
    mrb_bool raised = FALSE;
    mrb_value exception = mrb_protect_error(mrb, tb_script_log_define_body, NULL, &raised);
    if (raised)
    {
        mrb->exc = mrb_obj_ptr(exception);
        return tb_script_fail_raised(script);
    }
    return TB_SCRIPT_OK;
}
