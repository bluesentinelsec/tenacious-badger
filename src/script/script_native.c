/* Ruby defined in C, by a program or a native module, without mruby's
 * headers (badger/script.h, docs/scripting.md, decision 0036): classes whose
 * methods are C functions, the calls those functions are lent, and the
 * registry of native libraries that `require` finds by name.
 *
 * A method's function is never longjmp'd through: each helper that may make
 * Ruby raise does so under mrb_protect_error(), and leaves the exception
 * pending in the call, which the trampoline raises once the function has
 * returned. */
#include "badger/script.h"

#include "script_internal.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/str.h"

#include <mruby.h>
#include <mruby/class.h>
#include <mruby/data.h>
#include <mruby/error.h>
#include <mruby/proc.h>
#include <mruby/string.h>
#include <mruby/variable.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* The separator of a constant path: "Weather::Station". */
#define TB_SCRIPT_NATIVE_SEPARATOR "::"
#define TB_SCRIPT_NATIVE_SEPARATOR_LENGTH 2
/* The suffix a native library's name may not end in: a file's. */
#define TB_SCRIPT_NATIVE_FILE_SUFFIX ".rb"

/* ---------------------------------------------------------------------------
 * The registry of native libraries.
 * ------------------------------------------------------------------------- */

typedef struct tb_script_native_entry
{
    /* Its name points at `name`, the entry's own copy. */
    tb_script_library library;
    char *name;
    /* The states that required it and are not destroyed. */
    size_t users;
} tb_script_native_entry;

struct tb_script_libraries
{
    tb_script_native_entry **entries;
    size_t count;
    size_t capacity;
};

static size_t tb_script_libraries_index(const tb_script_libraries *libraries, const char *name)
{
    for (size_t index = 0; index < libraries->count; index++)
    {
        if (tb_str_equal(libraries->entries[index]->library.name, name))
        {
            return index;
        }
    }
    return SIZE_MAX;
}

tb_script_libraries *tb_script_libraries_create(void)
{
    return TB_NEW(tb_script_libraries);
}

static void tb_script_native_entry_release(tb_script_native_entry *entry)
{
    tb_str_free(NULL, entry->name);
    tb_free(entry);
}

void tb_script_libraries_destroy(tb_script_libraries *libraries)
{
    if (libraries == NULL)
    {
        return;
    }
    for (size_t index = 0; index < libraries->count; index++)
    {
        /* A state made with the registry outlives it otherwise. */
        TB_ASSERT(libraries->entries[index]->users == 0);
        tb_script_native_entry_release(libraries->entries[index]);
    }
    tb_free(libraries->entries);
    tb_free(libraries);
}

/* Whether a name has a component "." or "..": a name of a library is a
 * module path, which neither climbs nor stays. */
static bool tb_script_native_has_dots(const char *name)
{
    const size_t length = tb_str_length(name);
    size_t start = 0;
    while (start <= length)
    {
        size_t end = tb_str_find_char(name, start, length, '/');
        if (end == TB_STR_NOT_FOUND)
        {
            end = length;
        }
        const size_t part = end - start;
        const bool one_dot = part == 1 && name[start] == '.';
        const bool two_dots = part == 2 && name[start] == '.' && name[start + 1] == '.';
        if (one_dot || two_dots)
        {
            return true;
        }
        start = end + 1;
    }
    return false;
}

tb_script_result tb_script_libraries_add(tb_script_libraries *libraries,
                                         const tb_script_library *library)
{
    TB_ASSERT(libraries != NULL && library != NULL);
    if (library->name == NULL || library->define == NULL ||
        tb_script_name_fault(library->name) != NULL || tb_script_native_has_dots(library->name) ||
        tb_str_ends_with(library->name, TB_SCRIPT_NATIVE_FILE_SUFFIX))
    {
        return TB_SCRIPT_INVALID;
    }
    if (tb_script_libraries_index(libraries, library->name) != SIZE_MAX)
    {
        return TB_SCRIPT_DUPLICATE;
    }
    if (libraries->count == libraries->capacity)
    {
        const size_t capacity = libraries->capacity == 0 ? 4 : libraries->capacity * 2;
        libraries->entries = (tb_script_native_entry **)tb_realloc(
            libraries->entries, capacity * sizeof(*libraries->entries));
        libraries->capacity = capacity;
    }
    tb_script_native_entry *entry = TB_NEW(tb_script_native_entry);
    entry->library = *library;
    entry->name = tb_str_dup(NULL, library->name);
    entry->library.name = entry->name;
    libraries->entries[libraries->count] = entry;
    libraries->count += 1;
    return TB_SCRIPT_OK;
}

tb_script_result tb_script_libraries_remove(tb_script_libraries *libraries, const char *name)
{
    TB_ASSERT(libraries != NULL && name != NULL);
    const size_t index = tb_script_libraries_index(libraries, name);
    if (index == SIZE_MAX)
    {
        return TB_SCRIPT_NOT_FOUND;
    }
    if (libraries->entries[index]->users > 0)
    {
        return TB_SCRIPT_IN_USE;
    }
    tb_script_native_entry_release(libraries->entries[index]);
    for (size_t later = index + 1; later < libraries->count; later++)
    {
        libraries->entries[later - 1] = libraries->entries[later];
    }
    libraries->count -= 1;
    return TB_SCRIPT_OK;
}

size_t tb_script_libraries_users(const tb_script_libraries *libraries, const char *name)
{
    TB_ASSERT(libraries != NULL && name != NULL);
    const size_t index = tb_script_libraries_index(libraries, name);
    if (index == SIZE_MAX)
    {
        return 0;
    }
    return libraries->entries[index]->users;
}

size_t tb_script_libraries_count(const tb_script_libraries *libraries)
{
    TB_ASSERT(libraries != NULL);
    return libraries->count;
}

const tb_script_library *tb_script_libraries_at(const tb_script_libraries *libraries, size_t index)
{
    TB_ASSERT(libraries != NULL);
    if (index >= libraries->count)
    {
        return NULL;
    }
    return &libraries->entries[index]->library;
}

const tb_script_library *tb_script_libraries_find(const tb_script_libraries *libraries,
                                                  const char *name)
{
    TB_ASSERT(libraries != NULL && name != NULL);
    const size_t index = tb_script_libraries_index(libraries, name);
    if (index == SIZE_MAX)
    {
        return NULL;
    }
    return &libraries->entries[index]->library;
}

/* ---------------------------------------------------------------------------
 * Requiring a native library.
 * ------------------------------------------------------------------------- */

bool tb_script_native_require(tb_script *script, const char *name, bool *ran,
                              tb_script_result *outcome)
{
    *ran = false;
    *outcome = TB_SCRIPT_OK;
    if (script->libraries == NULL)
    {
        return false;
    }
    const size_t index = tb_script_libraries_index(script->libraries, name);
    if (index == SIZE_MAX)
    {
        return false;
    }
    if (tb_script_names_find(&script->native_required, name) != SIZE_MAX)
    {
        return true;
    }
    tb_script_native_entry *entry = script->libraries->entries[index];
    if (tb_script_names_find(&script->native_held, name) == SIZE_MAX)
    {
        /* From its first require, the state may hold what the library
         * defines, whether its definitions succeed or not. */
        tb_script_names_push(&script->native_held, tb_str_dup(NULL, name));
        entry->users += 1;
    }
    tb_script_clear_error(script);
    const tb_script_result defined = entry->library.define(script, entry->library.context);
    if (defined != TB_SCRIPT_OK)
    {
        const char *why = script->error.message[0] == '\0' ? tb_script_result_name(defined)
                                                           : script->error.message;
        char *message = tb_fmt_string(
            NULL, "cannot load such file -- %s (its definitions failed: %s)", name, why);
        *outcome = tb_script_fail(script, TB_SCRIPT_RAISED, "LoadError", message, "", 0, "");
        tb_str_free(NULL, message);
        return true;
    }
    tb_script_names_push(&script->native_required, tb_str_dup(NULL, name));
    *ran = true;
    return true;
}

/* ---------------------------------------------------------------------------
 * Classes defined in C.
 * ------------------------------------------------------------------------- */

typedef struct tb_script_native_method
{
    struct tb_script_native_class *owner;
    tb_script_method_function *function;
    uint32_t arguments;
    /* What its errors call it: "Weather::Station#reading". */
    char *title;
} tb_script_native_method;

struct tb_script_native_class
{
    struct tb_script_native_class *next;
    tb_script_release_function *release;
    void *context;
    tb_script_native_method *methods;
    size_t method_count;
};

/* What an instance of a class defined in C wraps. */
typedef struct tb_script_native_object
{
    void *object;
    const struct tb_script_native_class *owner;
} tb_script_native_object;

static void tb_script_native_object_free(mrb_state *mrb, void *data)
{
    (void)mrb;
    tb_script_native_object *wrapped = (tb_script_native_object *)data;
    if (wrapped->owner->release != NULL)
    {
        wrapped->owner->release(wrapped->object, wrapped->owner->context);
    }
    tb_free(wrapped);
}

static const mrb_data_type tb_script_native_object_type = {"Badger native object",
                                                           tb_script_native_object_free};

struct tb_script_call
{
    mrb_state *mrb;
    mrb_value self;
    const mrb_value *arguments;
    size_t count;
    const tb_script_native_method *method;
    mrb_value result;
    mrb_value exception;
    bool raised;
};

void tb_script_native_release(tb_script *script)
{
    struct tb_script_native_class *class_ = script->native_classes;
    while (class_ != NULL)
    {
        struct tb_script_native_class *next = class_->next;
        for (size_t index = 0; index < class_->method_count; index++)
        {
            tb_str_free(NULL, class_->methods[index].title);
        }
        tb_free(class_->methods);
        tb_free(class_);
        class_ = next;
    }
    script->native_classes = NULL;
    for (size_t index = 0; index < script->native_held.count; index++)
    {
        const size_t entry =
            tb_script_libraries_index(script->libraries, script->native_held.names[index]);
        /* A library is not removed while a state holds it. */
        TB_ASSERT(entry != SIZE_MAX);
        script->libraries->entries[entry]->users -= 1;
    }
    tb_script_names_release(&script->native_held);
    tb_script_names_release(&script->native_required);
}

/* Whether `length` bytes are a constant's name: a capital, then letters,
 * digits and underscores. */
static bool tb_script_native_is_constant(const char *name, size_t length)
{
    if (length == 0 || name[0] < 'A' || name[0] > 'Z')
    {
        return false;
    }
    for (size_t index = 1; index < length; index++)
    {
        const char c = name[index];
        const bool word =
            (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
        if (!word)
        {
            return false;
        }
    }
    return true;
}

/* Whether a path is constants joined by "::". */
static bool tb_script_native_is_path(const char *path)
{
    const size_t length = tb_str_length(path);
    size_t start = 0;
    while (start <= length)
    {
        size_t end = tb_str_find(path, start, length, TB_SCRIPT_NATIVE_SEPARATOR);
        if (end == TB_STR_NOT_FOUND)
        {
            end = length;
        }
        if (!tb_script_native_is_constant(path + start, end - start))
        {
            return false;
        }
        start = end + TB_SCRIPT_NATIVE_SEPARATOR_LENGTH;
    }
    return true;
}

/* Whether a name is a method's: a lower-case letter or an underscore, then
 * letters, digits and underscores, and at most one of ?, ! or = to end. */
static bool tb_script_native_is_method(const char *name)
{
    size_t length = tb_str_length(name);
    if (length == 0)
    {
        return false;
    }
    const char last = name[length - 1];
    if (last == '?' || last == '!' || last == '=')
    {
        length -= 1;
    }
    if (length == 0 || !((name[0] >= 'a' && name[0] <= 'z') || name[0] == '_'))
    {
        return false;
    }
    for (size_t index = 1; index < length; index++)
    {
        const char c = name[index];
        const bool word =
            (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
        if (!word)
        {
            return false;
        }
    }
    return true;
}

/* What a path's walk found. */
typedef enum tb_script_native_walk
{
    TB_SCRIPT_NATIVE_WALK_FREE,      /* the last constant is not defined */
    TB_SCRIPT_NATIVE_WALK_DEFINED,   /* the last constant is defined */
    TB_SCRIPT_NATIVE_WALK_NOT_MODULE /* a constant before the last is no module */
} tb_script_native_walk;

typedef struct tb_script_native_path_job
{
    const char *path;
    /* Set by the walk: the module the last constant is under, made where
     * `make` is set, and the last constant's name. */
    bool make;
    tb_script_native_walk walk;
    struct RClass *outer;
    mrb_sym last;
} tb_script_native_path_job;

/* Walks a path from Object: each constant before the last a module or a
 * class, made as a module where `make` is set and it is not defined. */
static void tb_script_native_walk_path(mrb_state *mrb, tb_script_native_path_job *job)
{
    const size_t length = tb_str_length(job->path);
    struct RClass *outer = mrb->object_class;
    size_t start = 0;
    job->walk = TB_SCRIPT_NATIVE_WALK_FREE;
    for (;;)
    {
        size_t end = tb_str_find(job->path, start, length, TB_SCRIPT_NATIVE_SEPARATOR);
        const bool last = end == TB_STR_NOT_FOUND;
        if (last)
        {
            end = length;
        }
        const mrb_sym name = mrb_intern(mrb, job->path + start, end - start);
        const bool defined = mrb_const_defined_at(mrb, mrb_obj_value(outer), name);
        if (last)
        {
            job->outer = outer;
            job->last = name;
            job->walk = defined ? TB_SCRIPT_NATIVE_WALK_DEFINED : TB_SCRIPT_NATIVE_WALK_FREE;
            return;
        }
        if (defined)
        {
            const mrb_value found = mrb_const_get(mrb, mrb_obj_value(outer), name);
            if (!mrb_class_p(found) && !mrb_module_p(found))
            {
                job->walk = TB_SCRIPT_NATIVE_WALK_NOT_MODULE;
                return;
            }
            outer = mrb_class_ptr(found);
        }
        else if (job->make)
        {
            outer = mrb_define_module_under_id(mrb, outer, name);
        }
        else
        {
            /* Nothing is under a module that is not there. */
            job->walk = TB_SCRIPT_NATIVE_WALK_FREE;
            job->outer = NULL;
            return;
        }
        start = end + TB_SCRIPT_NATIVE_SEPARATOR_LENGTH;
    }
}

static mrb_value tb_script_native_check_path(mrb_state *mrb, void *userdata)
{
    tb_script_native_walk_path(mrb, (tb_script_native_path_job *)userdata);
    return mrb_nil_value();
}

/* Records why a definition is refused, and returns its result. */
static tb_script_result tb_script_native_refuse(tb_script *script, tb_script_result result,
                                                const char *what, const char *why)
{
    char *message = tb_fmt_string(NULL, "%s: %s", what, why);
    tb_script_fail(script, result, "", message, "", 0, "");
    tb_str_free(NULL, message);
    return result;
}

/* Checks that a path may be defined: INVALID or DUPLICATE, recorded, or OK. */
static tb_script_result tb_script_native_check_free(tb_script *script, const char *path)
{
    if (!tb_script_native_is_path(path))
    {
        return tb_script_native_refuse(script, TB_SCRIPT_INVALID, path,
                                       "not a constant path, such as Weather::Station");
    }
    mrb_state *mrb = script->mrb;
    tb_script_native_path_job job = {path, false, TB_SCRIPT_NATIVE_WALK_FREE, NULL, 0};
    mrb_bool raised = FALSE;
    const mrb_value exception = mrb_protect_error(mrb, tb_script_native_check_path, &job, &raised);
    if (raised)
    {
        mrb->exc = mrb_obj_ptr(exception);
        return tb_script_fail_raised(script);
    }
    if (job.walk == TB_SCRIPT_NATIVE_WALK_NOT_MODULE)
    {
        return tb_script_native_refuse(script, TB_SCRIPT_INVALID, path,
                                       "a constant of its path is no module or class");
    }
    if (job.walk == TB_SCRIPT_NATIVE_WALK_DEFINED)
    {
        return tb_script_native_refuse(script, TB_SCRIPT_DUPLICATE, path,
                                       "a constant of the name is defined already");
    }
    return TB_SCRIPT_OK;
}

typedef struct tb_script_native_exception_job
{
    struct RClass *class_;
    const char *message;
} tb_script_native_exception_job;

static mrb_value tb_script_native_make_exception(mrb_state *mrb, void *userdata)
{
    const tb_script_native_exception_job *job = (const tb_script_native_exception_job *)userdata;
    return mrb_exc_new_str(mrb, job->class_, mrb_str_new_cstr(mrb, job->message));
}

/* Leaves an exception pending in a call, the first one only. */
static void tb_script_native_pend(tb_script_call *call, struct RClass *class_, const char *message)
{
    if (call->raised)
    {
        return;
    }
    tb_script_native_exception_job job = {class_, message};
    mrb_bool raised = FALSE;
    const mrb_value made =
        mrb_protect_error(call->mrb, tb_script_native_make_exception, &job, &raised);
    /* Out of memory, what was raised is the NoMemoryError: pending either way. */
    call->exception = made;
    call->raised = true;
}

/* Calls a method's function with its call, then raises what it left
 * pending, or returns its value. */
static mrb_value tb_script_native_invoke(mrb_state *mrb, mrb_value self)
{
    const tb_script_native_method *method =
        (const tb_script_native_method *)mrb_cptr(mrb_proc_cfunc_env_get(mrb, 0));
    const mrb_value *arguments = NULL;
    mrb_int count = 0;
    mrb_get_args(mrb, "*!", &arguments, &count);
    if (count != (mrb_int)method->arguments)
    {
        mrb_raisef(mrb, E_ARGUMENT_ERROR, "wrong number of arguments to %s (given %i, expected %i)",
                   method->title, count, (mrb_int)method->arguments);
    }
    tb_script_call call = {
        mrb, self, arguments, (size_t)count, method, mrb_nil_value(), mrb_nil_value(), false};
    method->function(&call, method->owner->context);
    if (call.raised)
    {
        mrb_exc_raise(mrb, call.exception);
    }
    return call.result;
}

typedef struct tb_script_native_class_job
{
    const tb_script_class *definition;
    struct tb_script_native_class *record;
} tb_script_native_class_job;

static mrb_value tb_script_native_define_class_body(mrb_state *mrb, void *userdata)
{
    tb_script_native_class_job *job = (tb_script_native_class_job *)userdata;
    tb_script_native_path_job path = {job->definition->name, true, TB_SCRIPT_NATIVE_WALK_FREE, NULL,
                                      0};
    tb_script_native_walk_path(mrb, &path);
    struct RClass *class_ =
        mrb_define_class_under_id(mrb, path.outer, path.last, mrb->object_class);
    MRB_SET_INSTANCE_TT(class_, MRB_TT_CDATA);
    for (size_t index = 0; index < job->definition->method_count; index++)
    {
        const tb_script_method *described = &job->definition->methods[index];
        tb_script_native_method *method = &job->record->methods[index];
        const mrb_value environment = mrb_cptr_value(mrb, method);
        struct RProc *proc =
            mrb_proc_new_cfunc_with_env(mrb, tb_script_native_invoke, 1, &environment);
        mrb_method_t defined = {0};
        MRB_METHOD_FROM_PROC(defined, proc);
        struct RClass *target = class_;
        if (described->singleton)
        {
            target = mrb_singleton_class_ptr(mrb, mrb_obj_value(class_));
        }
        mrb_define_method_raw(mrb, target, mrb_intern_cstr(mrb, described->name), defined);
    }
    return mrb_nil_value();
}

tb_script_result tb_script_define_class(tb_script *script, const tb_script_class *definition)
{
    TB_ASSERT(script != NULL && definition != NULL && definition->name != NULL);
    TB_ASSERT(definition->methods != NULL || definition->method_count == 0);
    tb_script_clear_error(script);
    for (size_t index = 0; index < definition->method_count; index++)
    {
        const tb_script_method *method = &definition->methods[index];
        if (method->name == NULL || !tb_script_native_is_method(method->name))
        {
            return tb_script_native_refuse(script, TB_SCRIPT_INVALID, definition->name,
                                           "a method's name is no Ruby method's");
        }
        if (method->function == NULL || method->arguments > TB_SCRIPT_MOST_ARGUMENTS)
        {
            return tb_script_native_refuse(script, TB_SCRIPT_INVALID, definition->name,
                                           "a method has no function, or too many arguments");
        }
    }
    const tb_script_result free_ = tb_script_native_check_free(script, definition->name);
    if (free_ != TB_SCRIPT_OK)
    {
        return free_;
    }
    /* The record is the state's from here, whatever the definition comes
     * to: a method defined before running out of memory points into it. */
    struct tb_script_native_class *record = TB_NEW(struct tb_script_native_class);
    record->release = definition->release;
    record->context = definition->context;
    record->method_count = definition->method_count;
    record->methods = (tb_script_native_method *)tb_calloc(
        definition->method_count == 0 ? 1 : definition->method_count, sizeof(*record->methods));
    for (size_t index = 0; index < definition->method_count; index++)
    {
        const tb_script_method *method = &definition->methods[index];
        record->methods[index] = TB_LITERAL(tb_script_native_method){
            .owner = record,
            .function = method->function,
            .arguments = method->arguments,
            .title = tb_fmt_string(NULL, "%s%s%s", definition->name, method->singleton ? "." : "#",
                                   method->name)};
    }
    record->next = script->native_classes;
    script->native_classes = record;
    tb_script_native_class_job job = {definition, record};
    mrb_bool raised = FALSE;
    const mrb_value exception =
        mrb_protect_error(script->mrb, tb_script_native_define_class_body, &job, &raised);
    if (raised)
    {
        script->mrb->exc = mrb_obj_ptr(exception);
        return tb_script_fail_raised(script);
    }
    return TB_SCRIPT_OK;
}

static mrb_value tb_script_native_define_error_body(mrb_state *mrb, void *userdata)
{
    tb_script_native_path_job *path = (tb_script_native_path_job *)userdata;
    tb_script_native_walk_path(mrb, path);
    struct RClass *badger_error = mrb_class_get_under(mrb, mrb_module_get(mrb, "Badger"), "Error");
    (void)mrb_define_class_under_id(mrb, path->outer, path->last, badger_error);
    return mrb_nil_value();
}

tb_script_result tb_script_define_error(tb_script *script, const char *name)
{
    TB_ASSERT(script != NULL && name != NULL);
    tb_script_clear_error(script);
    const tb_script_result free_ = tb_script_native_check_free(script, name);
    if (free_ != TB_SCRIPT_OK)
    {
        return free_;
    }
    tb_script_native_path_job path = {name, true, TB_SCRIPT_NATIVE_WALK_FREE, NULL, 0};
    mrb_bool raised = FALSE;
    const mrb_value exception =
        mrb_protect_error(script->mrb, tb_script_native_define_error_body, &path, &raised);
    if (raised)
    {
        script->mrb->exc = mrb_obj_ptr(exception);
        return tb_script_fail_raised(script);
    }
    return TB_SCRIPT_OK;
}

/* ---------------------------------------------------------------------------
 * A call's arguments, receiver, value and errors.
 * ------------------------------------------------------------------------- */

/* Leaves a TypeError pending for an argument not of the class wanted. */
static void tb_script_native_wrong_argument(tb_script_call *call, size_t index, const char *wanted)
{
    mrb_state *mrb = call->mrb;
    char *message =
        tb_fmt_string(NULL, "argument %zu of %s is %s, not %s", index + 1, call->method->title,
                      mrb_obj_classname(mrb, call->arguments[index]), wanted);
    tb_script_native_pend(call, E_TYPE_ERROR, message);
    tb_str_free(NULL, message);
}

bool tb_script_call_integer(tb_script_call *call, size_t index, int64_t *value)
{
    TB_ASSERT(call != NULL && value != NULL && index < call->count);
    const mrb_value argument = call->arguments[index];
    if (!mrb_integer_p(argument))
    {
        tb_script_native_wrong_argument(call, index, "an Integer");
        return false;
    }
    *value = (int64_t)mrb_integer(argument);
    return true;
}

bool tb_script_call_float(tb_script_call *call, size_t index, double *value)
{
    TB_ASSERT(call != NULL && value != NULL && index < call->count);
    const mrb_value argument = call->arguments[index];
    if (mrb_float_p(argument))
    {
        *value = (double)mrb_float(argument);
        return true;
    }
    if (mrb_integer_p(argument))
    {
        *value = (double)mrb_integer(argument);
        return true;
    }
    tb_script_native_wrong_argument(call, index, "a Float");
    return false;
}

bool tb_script_call_string(tb_script_call *call, size_t index, const char **text, size_t *length)
{
    TB_ASSERT(call != NULL && text != NULL && length != NULL && index < call->count);
    const mrb_value argument = call->arguments[index];
    if (!mrb_string_p(argument))
    {
        tb_script_native_wrong_argument(call, index, "a String");
        return false;
    }
    *text = RSTRING_PTR(argument);
    *length = (size_t)RSTRING_LEN(argument);
    return true;
}

bool tb_script_call_bool(tb_script_call *call, size_t index, bool *value)
{
    TB_ASSERT(call != NULL && value != NULL && index < call->count);
    const mrb_value argument = call->arguments[index];
    if (mrb_true_p(argument))
    {
        *value = true;
        return true;
    }
    if (mrb_false_p(argument) && !mrb_nil_p(argument))
    {
        *value = false;
        return true;
    }
    tb_script_native_wrong_argument(call, index, "true or false");
    return false;
}

void *tb_script_call_object(const tb_script_call *call)
{
    TB_ASSERT(call != NULL);
    if (!mrb_data_p(call->self) || DATA_TYPE(call->self) != &tb_script_native_object_type)
    {
        return NULL;
    }
    const tb_script_native_object *wrapped = (const tb_script_native_object *)DATA_PTR(call->self);
    return wrapped->object;
}

bool tb_script_call_set_object(tb_script_call *call, void *object)
{
    TB_ASSERT(call != NULL && object != NULL);
    if (!mrb_data_p(call->self) || DATA_PTR(call->self) != NULL)
    {
        return false;
    }
    tb_script_native_object *wrapped = TB_NEW(tb_script_native_object);
    wrapped->object = object;
    wrapped->owner = call->method->owner;
    DATA_TYPE(call->self) = &tb_script_native_object_type;
    DATA_PTR(call->self) = wrapped;
    return true;
}

/* A value a method returns, made under protection: an Integer or a Float
 * may be an object of the heap where values are boxed in a word. */
typedef enum tb_script_native_value_kind
{
    TB_SCRIPT_NATIVE_INTEGER,
    TB_SCRIPT_NATIVE_FLOAT,
    TB_SCRIPT_NATIVE_STRING
} tb_script_native_value_kind;

typedef struct tb_script_native_value_job
{
    tb_script_native_value_kind kind;
    int64_t integer;
    double number;
    const char *text;
    size_t length;
} tb_script_native_value_job;

static mrb_value tb_script_native_make_value(mrb_state *mrb, void *userdata)
{
    const tb_script_native_value_job *job = (const tb_script_native_value_job *)userdata;
    switch (job->kind)
    {
    case TB_SCRIPT_NATIVE_INTEGER:
        return mrb_int_value(mrb, (mrb_int)job->integer);
    case TB_SCRIPT_NATIVE_FLOAT:
        return mrb_float_value(mrb, (mrb_float)job->number);
    case TB_SCRIPT_NATIVE_STRING:
        return mrb_str_new(mrb, job->text, (mrb_int)job->length);
    }
    return mrb_nil_value();
}

/* Makes a value and gives it as the call's; out of memory, the
 * NoMemoryError is pending instead. */
static void tb_script_native_return(tb_script_call *call, tb_script_native_value_job *job)
{
    mrb_bool raised = FALSE;
    const mrb_value made = mrb_protect_error(call->mrb, tb_script_native_make_value, job, &raised);
    if (!raised)
    {
        call->result = made;
        return;
    }
    if (!call->raised)
    {
        call->exception = made;
        call->raised = true;
    }
}

void tb_script_return_integer(tb_script_call *call, int64_t value)
{
    TB_ASSERT(call != NULL);
    tb_script_native_value_job job = {TB_SCRIPT_NATIVE_INTEGER, value, 0.0, NULL, 0};
    tb_script_native_return(call, &job);
}

void tb_script_return_float(tb_script_call *call, double value)
{
    TB_ASSERT(call != NULL);
    tb_script_native_value_job job = {TB_SCRIPT_NATIVE_FLOAT, 0, value, NULL, 0};
    tb_script_native_return(call, &job);
}

void tb_script_return_string(tb_script_call *call, const char *text, size_t length)
{
    TB_ASSERT(call != NULL && (text != NULL || length == 0));
    tb_script_native_value_job job = {TB_SCRIPT_NATIVE_STRING, 0, 0.0, text == NULL ? "" : text,
                                      length};
    tb_script_native_return(call, &job);
}

void tb_script_return_bool(tb_script_call *call, bool value)
{
    TB_ASSERT(call != NULL);
    call->result = mrb_bool_value(value);
}

typedef struct tb_script_native_find_job
{
    const char *path;
    struct RClass *found;
} tb_script_native_find_job;

/* Finds the class a path names; NULL when it names none. */
static mrb_value tb_script_native_find_class(mrb_state *mrb, void *userdata)
{
    tb_script_native_find_job *job = (tb_script_native_find_job *)userdata;
    tb_script_native_path_job path = {job->path, false, TB_SCRIPT_NATIVE_WALK_FREE, NULL, 0};
    job->found = NULL;
    tb_script_native_walk_path(mrb, &path);
    if (path.walk != TB_SCRIPT_NATIVE_WALK_DEFINED)
    {
        return mrb_nil_value();
    }
    const mrb_value found = mrb_const_get(mrb, mrb_obj_value(path.outer), path.last);
    if (mrb_class_p(found))
    {
        job->found = mrb_class_ptr(found);
    }
    return mrb_nil_value();
}

void tb_script_call_raise(tb_script_call *call, const char *error_class, const char *message)
{
    TB_ASSERT(call != NULL && message != NULL);
    mrb_state *mrb = call->mrb;
    struct RClass *badger_error = mrb_class_get_under(mrb, mrb_module_get(mrb, "Badger"), "Error");
    if (error_class == NULL)
    {
        tb_script_native_pend(call, badger_error, message);
        return;
    }
    tb_script_native_find_job job = {error_class, NULL};
    if (tb_script_native_is_path(error_class))
    {
        mrb_bool raised = FALSE;
        (void)mrb_protect_error(mrb, tb_script_native_find_class, &job, &raised);
    }
    bool is_badger_error = false;
    for (struct RClass *ancestor = job.found; ancestor != NULL; ancestor = ancestor->super)
    {
        if (ancestor == badger_error)
        {
            is_badger_error = true;
            break;
        }
    }
    if (!is_badger_error)
    {
        char *described = tb_fmt_string(NULL, "%s is no Badger::Error, raised by %s: %s",
                                        error_class, call->method->title, message);
        tb_script_native_pend(call, E_TYPE_ERROR, described);
        tb_str_free(NULL, described);
        return;
    }
    tb_script_native_pend(call, job.found, message);
}
