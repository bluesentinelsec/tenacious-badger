/* Features (decision 0009): the catalog of the runtime's optional parts, the
 * grants a state checks, the definitions of those it is granted, and the
 * hooks that make the names of the rest raise Badger::FeatureMissing. Which
 * features are compiled in, CMake's TB_SCRIPT_FEATURES says, through the
 * generated script/script_features.h. */
#include "badger/script.h"

#include "script_feature.h"
#include "script_internal.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/process.h"
#include "badger/str.h"

#include "script/script_features.h"

#include <mruby.h>
#include <mruby/array.h>
#include <mruby/class.h>
#include <mruby/error.h>
#include <mruby/internal.h>
#include <mruby/string.h>
#include <mruby/variable.h>

#include <stdbool.h>
#include <stddef.h>

/* A feature, as the catalog knows it: what the public interface shows, the
 * names it defines at the top level and in Kernel, which the hooks answer
 * for when it is not granted, and its definition, when compiled in. */
typedef struct tb_script_feature_entry
{
    tb_script_feature info;
    const char *const *constants;
    size_t constant_count;
    const char *const *methods;
    size_t method_count;
    tb_script_feature_body *define;
} tb_script_feature_entry;

static const char *const tb_script_console_constants[] = {
    "ARGV", "STDIN", "STDOUT", "STDERR", "IO", "IOError", "SystemExit",
};

static const char *const tb_script_console_methods[] = {"gets", "exit", "abort", "warn"};

static const tb_script_feature_entry tb_script_features[] = {
    {
        {"console", "0.1.0",
         "ARGV, STDIN, STDOUT and STDERR, gets and puts on the real streams, and exit", NULL, 0,
         TB_SCRIPT_FEATURE_CONSOLE != 0},
        tb_script_console_constants,
        sizeof(tb_script_console_constants) / sizeof(tb_script_console_constants[0]),
        tb_script_console_methods,
        sizeof(tb_script_console_methods) / sizeof(tb_script_console_methods[0]),
#if TB_SCRIPT_FEATURE_CONSOLE
        tb_script_console_define,
#else
        NULL,
#endif
    },
};

#define TB_SCRIPT_FEATURE_TOTAL (sizeof(tb_script_features) / sizeof(tb_script_features[0]))

TB_STATIC_ASSERT(TB_SCRIPT_FEATURE_TOTAL <= TB_SCRIPT_FEATURE_SLOTS,
                 "a state keeps a grant for each feature the engine knows");

/* ---------------------------------------------------------------------------
 * The catalog.
 * ------------------------------------------------------------------------- */

size_t tb_script_feature_count(void)
{
    return TB_SCRIPT_FEATURE_TOTAL;
}

const tb_script_feature *tb_script_feature_at(size_t index)
{
    TB_ASSERT(index < TB_SCRIPT_FEATURE_TOTAL);
    return &tb_script_features[index].info;
}

const tb_script_feature *tb_script_feature_find(const char *name)
{
    TB_ASSERT(name != NULL);
    for (size_t index = 0; index < TB_SCRIPT_FEATURE_TOTAL; index++)
    {
        if (tb_str_equal(tb_script_features[index].info.name, name))
        {
            return &tb_script_features[index].info;
        }
    }
    return NULL;
}

static bool tb_script_features_name(const char *const *features, size_t count, const char *name)
{
    for (size_t index = 0; index < count; index++)
    {
        if (tb_str_equal(features[index], name))
        {
            return true;
        }
    }
    return false;
}

tb_script_result tb_script_features_check(const char *const *features, size_t count,
                                          const char **culprit)
{
    const char *unused = NULL;
    const char **blamed = culprit == NULL ? &unused : culprit;
    *blamed = NULL;
    if (features == NULL && count > 0)
    {
        return TB_SCRIPT_INVALID;
    }
    for (size_t index = 0; index < count; index++)
    {
        if (features[index] == NULL)
        {
            return TB_SCRIPT_INVALID;
        }
        const tb_script_feature *feature = tb_script_feature_find(features[index]);
        if (feature == NULL)
        {
            *blamed = features[index];
            return TB_SCRIPT_INVALID;
        }
        if (!feature->compiled)
        {
            *blamed = features[index];
            return TB_SCRIPT_UNAVAILABLE;
        }
    }
    for (size_t index = 0; index < count; index++)
    {
        const tb_script_feature *feature = tb_script_feature_find(features[index]);
        /* The loop above found each. */
        TB_ASSERT(feature != NULL);
        for (size_t need = 0; need < feature->need_count; need++)
        {
            if (!tb_script_features_name(features, count, feature->needs[need]))
            {
                *blamed = feature->needs[need];
                return TB_SCRIPT_INVALID;
            }
        }
    }
    return TB_SCRIPT_OK;
}

/* ---------------------------------------------------------------------------
 * The process's standard streams, as a console.
 * ------------------------------------------------------------------------- */

static bool tb_script_standard_write(void *context, tb_script_stream stream, const char *bytes,
                                     size_t length)
{
    (void)context;
    tb_process_stream which = stream == TB_SCRIPT_ERROR ? TB_PROCESS_ERROR : TB_PROCESS_OUTPUT;
    /* What the engine printed through the C runtime goes first, in order. */
    (void)tb_fmt_flush();
    return tb_process_write(which, bytes, length);
}

static bool tb_script_standard_read(void *context, char *bytes, size_t capacity, size_t *length)
{
    (void)context;
    return tb_process_read_input(bytes, capacity, length);
}

static bool tb_script_standard_flush(void *context)
{
    (void)context;
    return tb_fmt_flush();
}

static const tb_script_console tb_script_standard = {
    tb_script_standard_write,
    tb_script_standard_read,
    tb_script_standard_flush,
    NULL,
};

const tb_script_console *tb_script_standard_console(void)
{
    return &tb_script_standard;
}

/* ---------------------------------------------------------------------------
 * Names of features not granted.
 * ------------------------------------------------------------------------- */

/* The feature not granted that defines a name, or NULL. */
static const tb_script_feature_entry *tb_script_feature_naming(const tb_script *script,
                                                               const char *name, bool constant)
{
    for (size_t index = 0; index < TB_SCRIPT_FEATURE_TOTAL; index++)
    {
        const tb_script_feature_entry *entry = &tb_script_features[index];
        if (script->granted[index])
        {
            continue;
        }
        const char *const *names = constant ? entry->constants : entry->methods;
        size_t count = constant ? entry->constant_count : entry->method_count;
        if (tb_script_features_name(names, count, name))
        {
            return entry;
        }
    }
    return NULL;
}

static mrb_noreturn void tb_script_feature_raise(mrb_state *mrb, const char *name,
                                                 const tb_script_feature_entry *entry)
{
    struct RClass *badger = mrb_module_get(mrb, "Badger");
    struct RClass *missing = mrb_class_get_under(mrb, badger, "FeatureMissing");
    const char *feature = entry->info.name;
    mrb_value message =
        entry->info.compiled
            ? mrb_format(mrb,
                         "%s needs the feature %s, which this project does not grant: add \"%s\" "
                         "to \"features\" in project.json",
                         name, feature, feature)
            : mrb_format(mrb,
                         "%s needs the feature %s, which this build of the engine does not carry",
                         name, feature);
    mrb_value exception = mrb_exc_new_str(mrb, missing, message);
    mrb_iv_set(mrb, exception, mrb_intern_lit(mrb, "@feature"), mrb_str_new_cstr(mrb, feature));
    mrb_exc_raise(mrb, exception);
}

/* Module#const_missing(name): a constant of a feature not granted raises
 * Badger::FeatureMissing; any other, the NameError it always did. */
static mrb_value tb_script_m_const_missing(mrb_state *mrb, mrb_value self)
{
    mrb_sym name = 0;
    mrb_get_args(mrb, "n", &name);
    mrb_value text = mrb_sym_str(mrb, name);
    const tb_script_feature_entry *entry =
        tb_script_feature_naming((const tb_script *)mrb->ud, mrb_string_cstr(mrb, text), true);
    if (entry != NULL)
    {
        tb_script_feature_raise(mrb, mrb_string_cstr(mrb, text), entry);
    }
    return mrb_const_missing(mrb, self, name);
}

/* BasicObject#method_missing(name, *arguments): a method of a feature not
 * granted raises Badger::FeatureMissing; any other, the NoMethodError it
 * always did. */
static mrb_value tb_script_m_method_missing(mrb_state *mrb, mrb_value self)
{
    mrb_sym name = 0;
    const mrb_value *arguments = NULL;
    mrb_int count = 0;
    mrb_get_args(mrb, "n*", &name, &arguments, &count);
    mrb_value text = mrb_sym_str(mrb, name);
    const tb_script_feature_entry *entry =
        tb_script_feature_naming((const tb_script *)mrb->ud, mrb_string_cstr(mrb, text), false);
    if (entry != NULL)
    {
        tb_script_feature_raise(mrb, mrb_string_cstr(mrb, text), entry);
    }
    mrb_method_missing(mrb, name, self, mrb_ary_new_from_values(mrb, count, arguments));
}

/* Badger::FeatureMissing#feature: the name of the feature. */
static mrb_value tb_script_m_feature(mrb_state *mrb, mrb_value self)
{
    return mrb_iv_get(mrb, self, mrb_intern_lit(mrb, "@feature"));
}

/* Defines Badger::FeatureMissing, the hooks, and each feature granted. */
static mrb_value tb_script_features_body(mrb_state *mrb, void *userdata)
{
    tb_script *script = (tb_script *)userdata;
    struct RClass *badger = mrb_module_get(mrb, "Badger");
    struct RClass *error = mrb_class_get_under(mrb, badger, "Error");
    struct RClass *missing = mrb_define_class_under(mrb, badger, "FeatureMissing", error);
    mrb_define_method(mrb, missing, "feature", tb_script_m_feature, MRB_ARGS_NONE());
    mrb_define_method(mrb, mrb->module_class, "const_missing", tb_script_m_const_missing,
                      MRB_ARGS_REQ(1));
    mrb_define_private_method(mrb, mrb_class_get(mrb, "BasicObject"), "method_missing",
                              tb_script_m_method_missing, MRB_ARGS_ANY());
    for (size_t index = 0; index < TB_SCRIPT_FEATURE_TOTAL; index++)
    {
        if (script->granted[index])
        {
            TB_ASSERT(tb_script_features[index].define != NULL);
            (void)tb_script_features[index].define(mrb, script);
        }
    }
    return mrb_nil_value();
}

tb_script_result tb_script_features_define(tb_script *script)
{
    mrb_state *mrb = script->mrb;
    mrb_bool raised = FALSE;
    mrb_value exception = mrb_protect_error(mrb, tb_script_features_body, script, &raised);
    if (raised)
    {
        mrb->exc = mrb_obj_ptr(exception);
        return tb_script_fail_raised(script);
    }
    return TB_SCRIPT_OK;
}
