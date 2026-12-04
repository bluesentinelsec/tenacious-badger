/* Badger::Cli (badger/cli.h): a program's command line, written in C over
 * tb_cli_parse(). A method converts its arguments, calls the parser, and
 * converts the result. A bad declaration raises Badger::Cli::Error. Help,
 * the version and a wrong command line are written to the state's console
 * and end the program with SystemExit, as a command-line program exits. */
#include "script_internal.h"

#include "badger/assert.h"
#include "badger/cli.h"
#include "badger/memory.h"
#include "badger/naming.h"
#include "badger/str.h"

#include <mruby.h>
#include <mruby/array.h>
#include <mruby/class.h>
#include <mruby/data.h>
#include <mruby/error.h>
#include <mruby/hash.h>
#include <mruby/string.h>
#include <mruby/variable.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* How many arguments and options one program declares. tb_cli allows 128;
 * a program written in Ruby starts smaller, and says so when it is full. */
#define TB_SCRIPT_CLI_MOST 16

/* A declared name, in bytes, its NUL included. */
#define TB_SCRIPT_CLI_NAME 32

typedef enum tb_script_cli_kind
{
    TB_SCRIPT_CLI_FLAG,
    TB_SCRIPT_CLI_STRING,
    TB_SCRIPT_CLI_INTEGER,
    TB_SCRIPT_CLI_FLOAT
} tb_script_cli_kind;

/* One argument or option. Its destinations are what tb_cli_parse() writes. */
typedef struct tb_script_cli_entry
{
    char name[TB_SCRIPT_CLI_NAME];
    char long_name[TB_SCRIPT_CLI_NAME];
    char shown[TB_SCRIPT_CLI_NAME];
    char *help;
    char *text_default;
    char short_name;
    tb_script_cli_kind kind;
    bool argument;
    bool required;
    bool flag;
    int64_t integer;
    double number;
    const char *text;
} tb_script_cli_entry;

typedef struct tb_script_cli_program
{
    char *name;
    char *version;
    char *description;
    tb_script_cli_entry entries[TB_SCRIPT_CLI_MOST];
    size_t count;
    bool parsed;
} tb_script_cli_program;

static void tb_script_cli_release(mrb_state *mrb, void *data)
{
    tb_script_cli_program *program = data;
    (void)mrb;
    if (program == NULL)
    {
        return;
    }
    tb_str_free(NULL, program->name);
    tb_str_free(NULL, program->version);
    tb_str_free(NULL, program->description);
    for (size_t index = 0; index < program->count; index++)
    {
        tb_str_free(NULL, program->entries[index].help);
        tb_str_free(NULL, program->entries[index].text_default);
    }
    tb_free(program);
}

static const mrb_data_type tb_script_cli_type = {"Badger::Cli::Program", tb_script_cli_release};

static tb_script_cli_program *tb_script_cli_program_of(mrb_state *mrb, mrb_value self)
{
    return mrb_data_check_get_ptr(mrb, self, &tb_script_cli_type);
}

static struct RClass *tb_script_cli_error(mrb_state *mrb)
{
    return mrb_class_get_under(mrb, mrb_module_get_under(mrb, mrb_module_get(mrb, "Badger"), "Cli"),
                               "Error");
}

/* A letter, of either case. A project's binary keeps the case it is given. */
static bool tb_script_cli_letter(char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

/* A program's name, as badger new writes a binary and as it is typed: a
 * letter, then letters of either case, digits, _ and -. As long as a
 * project's binary. */
static bool tb_script_cli_program_name_ok(const char *name)
{
    if (name == NULL || !tb_script_cli_letter(name[0]))
    {
        return false;
    }
    size_t length = 0;
    for (const char *at = name; *at != '\0'; at++)
    {
        const char c = *at;
        const bool ok = tb_script_cli_letter(c) || (c >= '0' && c <= '9') || c == '_' || c == '-';
        if (!ok || length >= TB_NAME_BINARY_LIMIT)
        {
            return false;
        }
        length++;
    }
    return true;
}

/* A name a declaration may use: a letter, then letters, digits and _. */
static bool tb_script_cli_name_ok(const char *name)
{
    if (name == NULL || name[0] < 'a' || name[0] > 'z')
    {
        return false;
    }
    size_t length = 0;
    for (const char *at = name; *at != '\0'; at++)
    {
        const bool ok = (*at >= 'a' && *at <= 'z') || (*at >= '0' && *at <= '9') || *at == '_';
        if (!ok || length + 1 >= TB_SCRIPT_CLI_NAME)
        {
            return false;
        }
        length++;
    }
    return true;
}

/* --output-file from :output_file. The parser's long names use '-'. */
static void tb_script_cli_long_name(const char *name, char *out, size_t capacity)
{
    size_t index = 0;
    for (; name[index] != '\0' && index + 1 < capacity; index++)
    {
        out[index] = name[index] == '_' ? '-' : name[index];
    }
    out[index] = '\0';
}

static void tb_script_cli_shown(const char *name, char *out, size_t capacity)
{
    size_t index = 0;
    for (; name[index] != '\0' && index + 1 < capacity; index++)
    {
        const char c = name[index];
        out[index] = c >= 'a' && c <= 'z' ? (char)(c - 'a' + 'A') : c == '_' ? '-' : c;
    }
    out[index] = '\0';
}

static tb_script_cli_entry *tb_script_cli_find(tb_script_cli_program *program, const char *name)
{
    for (size_t index = 0; index < program->count; index++)
    {
        if (tb_str_equal(program->entries[index].name, name))
        {
            return &program->entries[index];
        }
    }
    return NULL;
}

static char *tb_script_cli_copy_string(mrb_state *mrb, mrb_value value, const char *what)
{
    if (!mrb_string_p(value))
    {
        mrb_raisef(mrb, tb_script_cli_error(mrb), "%s is a String, not %!v", what, value);
    }
    return tb_str_dup(NULL, RSTRING_PTR(value));
}

/* Badger::Cli.program(name, version:, description:). */
static mrb_value tb_script_cli_program_new(mrb_state *mrb, mrb_value self)
{
    const mrb_sym keywords[2] = {mrb_intern_lit(mrb, "version"),
                                 mrb_intern_lit(mrb, "description")};
    mrb_value options[2] = {0};
    mrb_kwargs kwargs = {2, 0, keywords, options, NULL};
    const char *name = NULL;
    mrb_get_args(mrb, "z:", &name, &kwargs);
    if (!tb_script_cli_program_name_ok(name))
    {
        mrb_raisef(mrb, tb_script_cli_error(mrb),
                   "a program's name is A-Z, a-z, 0-9, _ and -, from a letter, not %s", name);
    }
    struct RClass *program_class = mrb_class_get_under(mrb, mrb_class_ptr(self), "Program");
    struct RData *data = mrb_data_object_alloc(mrb, program_class, NULL, &tb_script_cli_type);
    tb_script_cli_program *program = TB_NEW(tb_script_cli_program);
    data->data = program;
    program->name = tb_str_dup(NULL, name);
    if (!mrb_undef_p(options[0]) && !mrb_nil_p(options[0]))
    {
        program->version = tb_script_cli_copy_string(mrb, options[0], "version");
    }
    if (!mrb_undef_p(options[1]) && !mrb_nil_p(options[1]))
    {
        program->description = tb_script_cli_copy_string(mrb, options[1], "description");
    }
    return mrb_obj_value(data);
}

static tb_script_cli_entry *tb_script_cli_add(mrb_state *mrb, tb_script_cli_program *program,
                                              const char *name)
{
    if (program->parsed)
    {
        mrb_raise(mrb, tb_script_cli_error(mrb), "the command line is already parsed");
    }
    if (!tb_script_cli_name_ok(name))
    {
        mrb_raisef(mrb, tb_script_cli_error(mrb),
                   "an argument's name is a-z, 0-9 and _, from a letter, not %s", name);
    }
    if (tb_script_cli_find(program, name) != NULL)
    {
        mrb_raisef(mrb, tb_script_cli_error(mrb), "\"%s\" is declared already", name);
    }
    if (program->count >= TB_SCRIPT_CLI_MOST)
    {
        mrb_raise(mrb, tb_script_cli_error(mrb), "a program declares at most 16 arguments");
    }
    tb_script_cli_entry *entry = &program->entries[program->count];
    memset(entry, 0, sizeof(*entry));
    (void)tb_fmt_buffer(entry->name, sizeof(entry->name), "%s", name);
    tb_script_cli_long_name(name, entry->long_name, sizeof(entry->long_name));
    tb_script_cli_shown(name, entry->shown, sizeof(entry->shown));
    program->count++;
    return entry;
}

static void tb_script_cli_set_doc(mrb_state *mrb, tb_script_cli_entry *entry, mrb_value doc)
{
    if (mrb_undef_p(doc) || mrb_nil_p(doc))
    {
        return;
    }
    entry->help = tb_script_cli_copy_string(mrb, doc, "doc");
}

/* program.argument(name, doc:, required:). A positional text. */
static mrb_value tb_script_cli_argument(mrb_state *mrb, mrb_value self)
{
    const mrb_sym keywords[2] = {mrb_intern_lit(mrb, "doc"), mrb_intern_lit(mrb, "required")};
    mrb_value options[2] = {0};
    mrb_kwargs kwargs = {2, 0, keywords, options, NULL};
    mrb_sym name = 0;
    mrb_get_args(mrb, "n:", &name, &kwargs);
    tb_script_cli_program *program = tb_script_cli_program_of(mrb, self);
    tb_script_cli_entry *entry = tb_script_cli_add(mrb, program, mrb_sym_name(mrb, name));
    entry->argument = true;
    entry->kind = TB_SCRIPT_CLI_STRING;
    entry->required = true;
    entry->text_default = tb_str_dup(NULL, "");
    entry->text = entry->text_default;
    tb_script_cli_set_doc(mrb, entry, options[0]);
    if (!mrb_undef_p(options[1]))
    {
        if (!mrb_true_p(options[1]) && !mrb_false_p(options[1]))
        {
            mrb_raisef(mrb, tb_script_cli_error(mrb), "required is true or false, not %!v",
                       options[1]);
        }
        entry->required = mrb_true_p(options[1]);
    }
    /* A required argument cannot follow an optional one. */
    bool saw_optional = false;
    for (size_t index = 0; index < program->count; index++)
    {
        const tb_script_cli_entry *const item = &program->entries[index];
        if (!item->argument)
        {
            continue;
        }
        if (item->required && saw_optional)
        {
            mrb_raise(mrb, tb_script_cli_error(mrb),
                      "a required argument cannot follow an optional one");
        }
        saw_optional = saw_optional || !item->required;
    }
    return self;
}

static tb_script_cli_kind tb_script_cli_kind_of(mrb_state *mrb, mrb_sym name)
{
    const char *text = mrb_sym_name(mrb, name);
    if (tb_str_equal(text, "flag"))
    {
        return TB_SCRIPT_CLI_FLAG;
    }
    if (tb_str_equal(text, "string"))
    {
        return TB_SCRIPT_CLI_STRING;
    }
    if (tb_str_equal(text, "integer"))
    {
        return TB_SCRIPT_CLI_INTEGER;
    }
    if (tb_str_equal(text, "float"))
    {
        return TB_SCRIPT_CLI_FLOAT;
    }
    mrb_raisef(mrb, tb_script_cli_error(mrb),
               "not a kind of option: %n (:flag, :string, :integer or :float)", name);
}

/* program.option(name, kind, short:, default:, doc:, required:). */
static mrb_value tb_script_cli_option(mrb_state *mrb, mrb_value self)
{
    const mrb_sym keywords[4] = {mrb_intern_lit(mrb, "short"), mrb_intern_lit(mrb, "default"),
                                 mrb_intern_lit(mrb, "doc"), mrb_intern_lit(mrb, "required")};
    mrb_value options[4] = {0};
    mrb_kwargs kwargs = {4, 0, keywords, options, NULL};
    mrb_sym name = 0;
    mrb_sym kind_name = 0;
    mrb_get_args(mrb, "nn:", &name, &kind_name, &kwargs);
    tb_script_cli_program *program = tb_script_cli_program_of(mrb, self);
    tb_script_cli_entry *entry = tb_script_cli_add(mrb, program, mrb_sym_name(mrb, name));
    entry->kind = tb_script_cli_kind_of(mrb, kind_name);
    entry->argument = false;
    if (!mrb_undef_p(options[0]) && !mrb_nil_p(options[0]))
    {
        if (!mrb_string_p(options[0]) || RSTRING_LEN(options[0]) != 1)
        {
            mrb_raisef(mrb, tb_script_cli_error(mrb), "short is one letter, not %!v", options[0]);
        }
        entry->short_name = RSTRING_PTR(options[0])[0];
    }
    tb_script_cli_set_doc(mrb, entry, options[2]);
    if (entry->kind == TB_SCRIPT_CLI_STRING)
    {
        entry->text_default = tb_str_dup(NULL, "");
        entry->text = entry->text_default;
    }
    if (!mrb_undef_p(options[1]) && !mrb_nil_p(options[1]))
    {
        if (entry->kind == TB_SCRIPT_CLI_FLAG)
        {
            if (!mrb_true_p(options[1]) && !mrb_false_p(options[1]))
            {
                mrb_raise(mrb, tb_script_cli_error(mrb), "a flag's default is true or false");
            }
            entry->flag = mrb_true_p(options[1]);
        }
        else if (entry->kind == TB_SCRIPT_CLI_STRING)
        {
            tb_str_free(NULL, entry->text_default);
            entry->text_default = tb_script_cli_copy_string(mrb, options[1], "default");
            entry->text = entry->text_default;
        }
        else if (entry->kind == TB_SCRIPT_CLI_INTEGER)
        {
            if (!mrb_integer_p(options[1]))
            {
                mrb_raise(mrb, tb_script_cli_error(mrb), "an integer's default is an Integer");
            }
            entry->integer = (int64_t)mrb_integer(options[1]);
        }
        else
        {
            if (!mrb_float_p(options[1]) && !mrb_integer_p(options[1]))
            {
                mrb_raise(mrb, tb_script_cli_error(mrb), "a float's default is a Float");
            }
            entry->number = mrb_float(options[1]);
        }
    }
    if (!mrb_undef_p(options[3]) && !mrb_nil_p(options[3]))
    {
        if (entry->kind == TB_SCRIPT_CLI_FLAG)
        {
            mrb_raise(mrb, tb_script_cli_error(mrb), "a flag cannot be required");
        }
        if (!mrb_true_p(options[3]) && !mrb_false_p(options[3]))
        {
            mrb_raise(mrb, tb_script_cli_error(mrb), "required is true or false");
        }
        entry->required = mrb_true_p(options[3]);
    }
    return self;
}

typedef struct tb_script_cli_sink
{
    tb_script *script;
    tb_script_stream stream;
} tb_script_cli_sink;

static void tb_script_cli_write(void *context, const char *bytes, size_t length)
{
    tb_script_cli_sink *sink = context;
    const tb_script_console *console = sink->script->console;
    if (console != NULL && console->write_stream != NULL)
    {
        (void)console->write_stream(console->context, sink->stream, bytes, length);
    }
}

static void tb_script_cli_stop(mrb_state *mrb, int status)
{
    if (mrb_class_defined(mrb, "SystemExit"))
    {
        mrb_value exception =
            mrb_exc_new_str(mrb, mrb_class_get(mrb, "SystemExit"), mrb_str_new_lit(mrb, "exit"));
        mrb_iv_set(mrb, exception, mrb_intern_lit(mrb, "@status"), mrb_int_value(mrb, status));
        mrb_exc_raise(mrb, exception);
    }
    mrb_raisef(mrb, tb_script_cli_error(mrb),
               "the command line ended with status %d; grant the console feature for SystemExit",
               status);
}

/* The value a declaration took: a flag, a number, or the text of anything else. */
static mrb_value tb_script_cli_entry_value(mrb_state *mrb, const tb_script_cli_entry *entry)
{
    if (entry->kind == TB_SCRIPT_CLI_FLAG && !entry->argument)
    {
        return mrb_bool_value(entry->flag);
    }
    if (entry->kind == TB_SCRIPT_CLI_INTEGER)
    {
        return mrb_int_value(mrb, (mrb_int)entry->integer);
    }
    if (entry->kind == TB_SCRIPT_CLI_FLOAT)
    {
        return mrb_float_value(mrb, entry->number);
    }
    const char *text = entry->text != NULL ? entry->text : "";
    return mrb_str_new_cstr(mrb, text);
}

/* program.parse(args): the values, or SystemExit after help, version or an error. */
static mrb_value tb_script_cli_parse(mrb_state *mrb, mrb_value self)
{
    mrb_value args = mrb_nil_value();
    mrb_get_args(mrb, "A", &args);
    tb_script_cli_program *program = tb_script_cli_program_of(mrb, self);
    if (program->parsed)
    {
        mrb_raise(mrb, tb_script_cli_error(mrb), "the command line is already parsed");
    }
    program->parsed = true;

    tb_cli_option options[TB_SCRIPT_CLI_MOST] = {0};
    for (size_t index = 0; index < program->count; index++)
    {
        tb_script_cli_entry *entry = &program->entries[index];
        tb_cli_option *option = &options[index];
        option->help = entry->help;
        option->required = entry->required;
        if (entry->argument)
        {
            option->name = entry->shown;
            option->text = &entry->text;
        }
        else
        {
            option->long_name = entry->long_name;
            option->short_name = entry->short_name;
            if (entry->kind == TB_SCRIPT_CLI_FLAG)
            {
                option->flag = &entry->flag;
            }
            else if (entry->kind == TB_SCRIPT_CLI_STRING)
            {
                option->text = &entry->text;
            }
            else if (entry->kind == TB_SCRIPT_CLI_INTEGER)
            {
                option->integer = &entry->integer;
            }
            else
            {
                option->number = &entry->number;
            }
        }
    }
    const tb_cli_command command = {.name = program->name,
                                    .version = program->version,
                                    .description = program->description,
                                    .options = options,
                                    .option_count = program->count};

    const mrb_int given = RARRAY_LEN(args);
    const size_t count = (size_t)given + 1u;
    char **arguments = tb_calloc(count, sizeof(*arguments));
    arguments[0] = program->name;
    for (mrb_int index = 0; index < given; index++)
    {
        mrb_value item = mrb_ary_entry(args, index);
        if (!mrb_string_p(item))
        {
            tb_free(arguments);
            mrb_raisef(mrb, tb_script_cli_error(mrb), "an argument is a String, not %!v", item);
        }
        arguments[(size_t)index + 1u] = tb_str_dup(NULL, RSTRING_PTR(item));
    }

    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;
    const tb_cli_result result =
        tb_cli_parse(&command, count, (const char *const *)arguments, &outcome);
    if (result != TB_CLI_OK)
    {
        tb_script *script = mrb->ud;
        tb_script_cli_sink out = {script, TB_SCRIPT_OUTPUT};
        tb_script_cli_sink err = {script, TB_SCRIPT_ERROR};
        const int status =
            tb_cli_finish_to(&outcome, tb_script_cli_write, &out, tb_script_cli_write, &err);
        for (size_t index = 1; index < count; index++)
        {
            tb_str_free(NULL, arguments[index]);
        }
        tb_free(arguments);
        tb_script_cli_stop(mrb, status);
    }

    mrb_value hash = mrb_hash_new(mrb);
    for (size_t index = 0; index < program->count; index++)
    {
        tb_script_cli_entry *entry = &program->entries[index];
        mrb_value key = mrb_symbol_value(mrb_intern_cstr(mrb, entry->name));
        mrb_hash_set(mrb, hash, key, tb_script_cli_entry_value(mrb, entry));
    }
    for (size_t index = 1; index < count; index++)
    {
        tb_str_free(NULL, arguments[index]);
    }
    tb_free(arguments);

    struct RClass *values_class = mrb_class_get_under(
        mrb, mrb_module_get_under(mrb, mrb_module_get(mrb, "Badger"), "Cli"), "Values");
    mrb_value values = mrb_obj_value(mrb_obj_alloc(mrb, MRB_TT_OBJECT, values_class));
    mrb_iv_set(mrb, values, mrb_intern_lit(mrb, "@values"), hash);
    return values;
}

/* values[name]: the argument or option of that name. */
static mrb_value tb_script_cli_get(mrb_state *mrb, mrb_value self)
{
    mrb_value name = mrb_nil_value();
    mrb_get_args(mrb, "o", &name);
    if (mrb_string_p(name))
    {
        name = mrb_symbol_value(mrb_intern_str(mrb, name));
    }
    else if (!mrb_symbol_p(name))
    {
        mrb_raisef(mrb, tb_script_cli_error(mrb), "a value's name is a Symbol or a String, not %!v",
                   name);
    }
    mrb_value hash = mrb_iv_get(mrb, self, mrb_intern_lit(mrb, "@values"));
    if (!mrb_hash_p(hash) || !mrb_hash_key_p(mrb, hash, name))
    {
        mrb_raisef(mrb, tb_script_cli_error(mrb), "no argument %!v", name);
    }
    return mrb_hash_get(mrb, hash, name);
}

static mrb_value tb_script_cli_define_body(mrb_state *mrb, void *userdata)
{
    (void)userdata;
    struct RClass *badger = mrb_module_get(mrb, "Badger");
    struct RClass *error = mrb_class_get_under(mrb, badger, "Error");
    struct RClass *cli = mrb_define_module_under(mrb, badger, "Cli");
    mrb_define_class_under(mrb, cli, "Error", error);
    struct RClass *program = mrb_define_class_under(mrb, cli, "Program", mrb->object_class);
    struct RClass *values = mrb_define_class_under(mrb, cli, "Values", mrb->object_class);
    mrb_define_module_function(mrb, cli, "program", tb_script_cli_program_new,
                               MRB_ARGS_REQ(1) | MRB_ARGS_KEY(2, 0));
    mrb_define_method(mrb, program, "argument", tb_script_cli_argument,
                      MRB_ARGS_REQ(1) | MRB_ARGS_KEY(2, 0));
    mrb_define_method(mrb, program, "option", tb_script_cli_option,
                      MRB_ARGS_REQ(2) | MRB_ARGS_KEY(4, 0));
    mrb_define_method(mrb, program, "parse", tb_script_cli_parse, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, values, "[]", tb_script_cli_get, MRB_ARGS_REQ(1));
    return mrb_nil_value();
}

tb_script_result tb_script_cli_define(tb_script *script)
{
    mrb_state *mrb = script->mrb;
    mrb_bool raised = FALSE;
    mrb_value exception = mrb_protect_error(mrb, tb_script_cli_define_body, NULL, &raised);
    if (!raised)
    {
        return TB_SCRIPT_OK;
    }
    script->mrb->exc = mrb_obj_ptr(exception);
    return tb_script_fail_raised(script);
}
