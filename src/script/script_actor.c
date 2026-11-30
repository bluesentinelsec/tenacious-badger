/* Script classes of Badger::Actor: their properties, in the data model's
 * type registry; their signals; and the instances the engine makes of them
 * and drives through their hooks (badger/script.h, docs/scripting.md). */
#include "badger/script.h"

#include "script_internal.h"

#include "badger/assert.h"
#include "badger/data.h"
#include "badger/decimal.h"
#include "badger/memory.h"
#include "badger/str.h"

#include <mruby.h>
#include <mruby/array.h>
#include <mruby/class.h>
#include <mruby/data.h>
#include <mruby/error.h>
#include <mruby/hash.h>
#include <mruby/numeric.h>
#include <mruby/proc.h>
#include <mruby/string.h>
#include <mruby/variable.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* A class's properties: a Hash of each name, a Symbol, to [kind, default],
 * in the order they were declared. */
#define TB_SCRIPT_PROPERTIES "@__badger_properties"
/* A class's signals: an Array of Symbols. */
#define TB_SCRIPT_SIGNALS "@__badger_signals"
/* A class's type in the registry, when the state has one. */
#define TB_SCRIPT_TYPE "@__badger_type"
/* Numbers tb_script_instance_floats() reads at most: a 4 by 4 matrix's. */
#define TB_SCRIPT_MOST_NUMBERS 16
/* An enum's choices, at most. */
#define TB_SCRIPT_MOST_CHOICES 64
/* The name errors and backtraces give the Ruby half of Badger::Actor. */
#define TB_SCRIPT_PRELUDE_NAME "(badger)"

/* The Ruby half of Badger::Actor: signals, and what the C half does not
 * need to do. The C half, below, declares properties and registers types. */
static const char tb_script_prelude[] =
    "module Badger\n"
    "  class Actor\n"
    "    @__badger_properties = {}\n"
    "    @__badger_signals = []\n"
    "\n"
    "    attr_reader :id\n"
    "\n"
    "    def self.signal(*names)\n"
    "      names.each do |name|\n"
    "        unless name.is_a?(Symbol)\n"
    "          raise ArgumentError, \"a signal is named by a Symbol, not #{name.inspect}\"\n"
    "        end\n"
    "        @__badger_signals << name unless @__badger_signals.include?(name)\n"
    "      end\n"
    "      nil\n"
    "    end\n"
    "\n"
    "    def self.signals\n"
    "      @__badger_signals.dup\n"
    "    end\n"
    "\n"
    "    def self.properties\n"
    "      @__badger_properties.keys\n"
    "    end\n"
    "\n"
    "    def connect(signal, handler = nil, &block)\n"
    "      __badger_declared(signal)\n"
    "      handler = block || handler\n"
    "      unless handler.respond_to?(:call)\n"
    "        raise ArgumentError, \"a handler of #{signal.inspect} must respond to call\"\n"
    "      end\n"
    "      @__badger_connections ||= {}\n"
    "      (@__badger_connections[signal] ||= []) << handler\n"
    "      handler\n"
    "    end\n"
    "\n"
    "    def disconnect(signal, handler)\n"
    "      __badger_declared(signal)\n"
    "      handlers = @__badger_connections && @__badger_connections[signal]\n"
    "      return false unless handlers && handlers.include?(handler)\n"
    "      handlers.delete(handler)\n"
    "      true\n"
    "    end\n"
    "\n"
    "    def emit(signal, *arguments)\n"
    "      __badger_declared(signal)\n"
    "      handlers = @__badger_connections && @__badger_connections[signal]\n"
    "      handlers.dup.each { |handler| handler.call(*arguments) } if handlers\n"
    "      self\n"
    "    end\n"
    "\n"
    "    private\n"
    "\n"
    "    def __badger_declared(signal)\n"
    "      return if self.class.signals.include?(signal)\n"
    "      raise ArgumentError, \"#{self.class} declares no signal #{signal.inspect}\"\n"
    "    end\n"
    "  end\n"
    "end\n";

struct tb_script_instance
{
    tb_script *script;
    /* The Ruby object. */
    mrb_value object;
    /* The C handlers connected to it: an Array of their data objects. */
    mrb_value handlers;
    /* [object, handlers], kept from the garbage collector while the instance lives. */
    mrb_value kept;
    /* The actor's ID, on the engine's heap. */
    char *id;
    tb_script_instance *previous;
    tb_script_instance *next;
};

/* A C function connected to a signal. Its data object belongs to Ruby; the
 * instance forgets it, when it is destroyed, by clearing `instance`. */
typedef struct tb_script_handler
{
    tb_script_signal_function *function;
    void *context;
    tb_script_instance *instance;
    mrb_sym signal;
} tb_script_handler;

static void tb_script_handler_free(mrb_state *mrb, void *handler)
{
    mrb_free(mrb, handler);
}

static const mrb_data_type tb_script_handler_type = {"Badger::Handler", tb_script_handler_free};

/* ---------------------------------------------------------------------------
 * Kinds of properties.
 * ------------------------------------------------------------------------- */

typedef struct tb_script_kind
{
    const char *name;
    tb_data_kind kind;
    /* Numbers of a vector or a color; 0 for any other kind. */
    size_t numbers;
} tb_script_kind;

static const tb_script_kind tb_script_kinds[] = {
    {"bool", TB_DATA_KIND_BOOL, 0},   {"int", TB_DATA_KIND_INT, 0},
    {"float", TB_DATA_KIND_FLOAT, 0}, {"string", TB_DATA_KIND_STRING, 0},
    {"enum", TB_DATA_KIND_ENUM, 0},   {"vec2", TB_DATA_KIND_VEC2, 2},
    {"vec3", TB_DATA_KIND_VEC3, 3},   {"vec4", TB_DATA_KIND_VEC4, 4},
    {"color", TB_DATA_KIND_COLOR, 4}, {"resource", TB_DATA_KIND_RESOURCE, 0},
    {"scene", TB_DATA_KIND_SCENE, 0}, {"actor", TB_DATA_KIND_ACTOR, 0},
};

#define TB_SCRIPT_KIND_COUNT (sizeof(tb_script_kinds) / sizeof(tb_script_kinds[0]))

/* A symbol's name, in a String of its own. mrb_sym_name() decodes a short
 * symbol, which word boxing keeps inside the symbol's value, into one buffer
 * that its next call reuses. */
static const char *tb_script_symbol_text(mrb_state *mrb, mrb_sym symbol)
{
    return RSTRING_CSTR(mrb, mrb_sym_str(mrb, symbol));
}

static const tb_script_kind *tb_script_kind_named(const char *name)
{
    for (size_t index = 0; index < TB_SCRIPT_KIND_COUNT; index++)
    {
        if (tb_str_equal(tb_script_kinds[index].name, name))
        {
            return &tb_script_kinds[index];
        }
    }
    return NULL;
}

static bool tb_script_kind_is_text(const tb_script_kind *kind)
{
    return kind->kind == TB_DATA_KIND_STRING || kind->kind == TB_DATA_KIND_RESOURCE ||
           kind->kind == TB_DATA_KIND_SCENE || kind->kind == TB_DATA_KIND_ACTOR;
}

static bool tb_script_kind_has_numbers(const tb_script_kind *kind)
{
    return kind->kind == TB_DATA_KIND_INT || kind->kind == TB_DATA_KIND_FLOAT || kind->numbers > 0;
}

/* A property's name is a field's, as files write keys: a-z 0-9 _, from a letter. */
static bool tb_script_valid_property_name(const char *name)
{
    if (name[0] < 'a' || name[0] > 'z')
    {
        return false;
    }
    for (size_t index = 1; name[index] != '\0'; index++)
    {
        const char c = name[index];
        const bool lower = c >= 'a' && c <= 'z';
        const bool digit = c >= '0' && c <= '9';
        if (!lower && !digit && c != '_')
        {
            return false;
        }
    }
    return true;
}

static bool tb_script_finite(double value)
{
    /* Infinities and NaN give NaN; every finite value gives 0. */
    return value - value == 0.0;
}

/* ---------------------------------------------------------------------------
 * Defaults: Ruby values, and the JSON text the registry takes.
 * ------------------------------------------------------------------------- */

static mrb_value tb_script_number(mrb_state *mrb, mrb_value value, const char *what)
{
    if (mrb_integer_p(value))
    {
        return mrb_float_value(mrb, (mrb_float)mrb_integer(value));
    }
    if (mrb_float_p(value) && tb_script_finite(mrb_float(value)))
    {
        return value;
    }
    mrb_raisef(mrb, E_TYPE_ERROR, "%s must be a finite number, not %!v", what, value);
}

/* An enum's choices: a non-empty Array of Symbols or Strings, as Symbols. */
static mrb_value tb_script_choices(mrb_state *mrb, mrb_value given)
{
    if (!mrb_array_p(given) || RARRAY_LEN(given) == 0 || RARRAY_LEN(given) > TB_SCRIPT_MOST_CHOICES)
    {
        mrb_raisef(mrb, E_ARGUMENT_ERROR,
                   "an enum's choices are an Array of 1 to %d Symbols, not %!v",
                   TB_SCRIPT_MOST_CHOICES, given);
    }
    mrb_value choices = mrb_ary_new_capa(mrb, RARRAY_LEN(given));
    for (mrb_int index = 0; index < RARRAY_LEN(given); index++)
    {
        mrb_value choice = RARRAY_PTR(given)[index];
        if (mrb_string_p(choice))
        {
            choice = mrb_symbol_value(mrb_intern_str(mrb, choice));
        }
        if (!mrb_symbol_p(choice))
        {
            mrb_raisef(mrb, E_TYPE_ERROR, "an enum's choice is a Symbol, not %!v", choice);
        }
        mrb_ary_push(mrb, choices, choice);
    }
    return choices;
}

static bool tb_script_includes(mrb_state *mrb, mrb_value array, mrb_value value)
{
    for (mrb_int index = 0; index < RARRAY_LEN(array); index++)
    {
        if (mrb_obj_eq(mrb, RARRAY_PTR(array)[index], value))
        {
            return true;
        }
    }
    return false;
}

/* A property's default, given or the kind's own, as the instance's value. */
static mrb_value tb_script_default(mrb_state *mrb, const tb_script_kind *kind, mrb_value given,
                                   mrb_value choices)
{
    const bool absent = mrb_undef_p(given) || mrb_nil_p(given);
    if (kind->kind == TB_DATA_KIND_BOOL)
    {
        if (absent)
        {
            return mrb_false_value();
        }
        if (!mrb_true_p(given) && !mrb_false_p(given))
        {
            mrb_raisef(mrb, E_TYPE_ERROR, "a bool's default is true or false, not %!v", given);
        }
        return given;
    }
    if (kind->kind == TB_DATA_KIND_INT)
    {
        if (absent)
        {
            return mrb_int_value(mrb, 0);
        }
        if (!mrb_integer_p(given))
        {
            mrb_raisef(mrb, E_TYPE_ERROR, "an int's default is an Integer, not %!v", given);
        }
        return given;
    }
    if (kind->kind == TB_DATA_KIND_FLOAT)
    {
        return absent ? mrb_float_value(mrb, 0.0)
                      : tb_script_number(mrb, given, "a float's default");
    }
    if (kind->kind == TB_DATA_KIND_ENUM)
    {
        if (absent)
        {
            return RARRAY_PTR(choices)[0];
        }
        mrb_value choice =
            mrb_string_p(given) ? mrb_symbol_value(mrb_intern_str(mrb, given)) : given;
        if (!mrb_symbol_p(choice) || !tb_script_includes(mrb, choices, choice))
        {
            mrb_raisef(mrb, E_ARGUMENT_ERROR, "an enum's default is one of %!v, not %!v", choices,
                       given);
        }
        return choice;
    }
    if (kind->numbers > 0)
    {
        const double fill = kind->kind == TB_DATA_KIND_COLOR ? 1.0 : 0.0;
        mrb_value numbers = mrb_ary_new_capa(mrb, (mrb_int)kind->numbers);
        if (!absent && (!mrb_array_p(given) || RARRAY_LEN(given) != (mrb_int)kind->numbers))
        {
            mrb_raisef(mrb, E_TYPE_ERROR, "a %s's default is an Array of %d numbers, not %!v",
                       kind->name, (int)kind->numbers, given);
        }
        for (size_t index = 0; index < kind->numbers; index++)
        {
            mrb_value number =
                absent ? mrb_float_value(mrb, fill)
                       : tb_script_number(mrb, RARRAY_PTR(given)[index], "a vector's number");
            mrb_ary_push(mrb, numbers, number);
        }
        return numbers;
    }
    TB_ASSERT(tb_script_kind_is_text(kind));
    if (absent)
    {
        return mrb_str_new(mrb, NULL, 0);
    }
    if (!mrb_string_p(given))
    {
        mrb_raisef(mrb, E_TYPE_ERROR, "a %s's default is a String, not %!v", kind->name, given);
    }
    return mrb_str_dup(mrb, given);
}

/* Appends text to JSON as a string. */
static void tb_script_json_string(mrb_state *mrb, mrb_value json, const char *text, size_t length)
{
    static const char hex[] = "0123456789abcdef";
    mrb_str_cat_lit(mrb, json, "\"");
    for (size_t index = 0; index < length; index++)
    {
        const unsigned char c = (unsigned char)text[index];
        if (c == '"' || c == '\\')
        {
            const char escaped[2] = {'\\', (char)c};
            mrb_str_cat(mrb, json, escaped, sizeof(escaped));
        }
        else if (c < 0x20)
        {
            const char escaped[6] = {'\\', 'u', '0', '0', hex[c >> 4], hex[c & 0xf]};
            mrb_str_cat(mrb, json, escaped, sizeof(escaped));
        }
        else
        {
            mrb_str_cat(mrb, json, (const char *)&text[index], 1);
        }
    }
    mrb_str_cat_lit(mrb, json, "\"");
}

static void tb_script_json_number(mrb_state *mrb, mrb_value json, double value)
{
    char text[TB_DECIMAL_SHORTEST_SIZE] = {0};
    size_t required = 0;
    (void)tb_decimal_shortest(value, text, sizeof(text), &required);
    mrb_str_cat_cstr(mrb, json, text);
}

/* A default, as the JSON text the registry takes. */
static mrb_value tb_script_default_json(mrb_state *mrb, const tb_script_kind *kind, mrb_value value)
{
    mrb_value json = mrb_str_new(mrb, NULL, 0);
    if (kind->kind == TB_DATA_KIND_BOOL)
    {
        mrb_str_cat_cstr(mrb, json, mrb_true_p(value) ? "true" : "false");
    }
    else if (kind->kind == TB_DATA_KIND_INT)
    {
        mrb_str_cat_str(mrb, json, mrb_integer_to_str(mrb, value, 10));
    }
    else if (kind->kind == TB_DATA_KIND_FLOAT)
    {
        tb_script_json_number(mrb, json, mrb_float(value));
    }
    else if (kind->kind == TB_DATA_KIND_ENUM)
    {
        mrb_int length = 0;
        const char *name = mrb_sym_name_len(mrb, mrb_symbol(value), &length);
        tb_script_json_string(mrb, json, name, (size_t)length);
    }
    else if (kind->numbers > 0)
    {
        mrb_str_cat_lit(mrb, json, "[");
        for (mrb_int index = 0; index < RARRAY_LEN(value); index++)
        {
            if (index > 0)
            {
                mrb_str_cat_lit(mrb, json, ", ");
            }
            tb_script_json_number(mrb, json, mrb_float(RARRAY_PTR(value)[index]));
        }
        mrb_str_cat_lit(mrb, json, "]");
    }
    else
    {
        tb_script_json_string(mrb, json, RSTRING_PTR(value), (size_t)RSTRING_LEN(value));
    }
    return json;
}

/* ---------------------------------------------------------------------------
 * Declaring classes and properties.
 * ------------------------------------------------------------------------- */

static mrb_value tb_script_class_iv(mrb_state *mrb, mrb_value klass, const char *name)
{
    return mrb_iv_get(mrb, klass, mrb_intern_cstr(mrb, name));
}

static tb_data_type *tb_script_class_type(mrb_state *mrb, mrb_value klass)
{
    mrb_value type = tb_script_class_iv(mrb, klass, TB_SCRIPT_TYPE);
    return mrb_cptr_p(type) ? mrb_cptr(type) : NULL;
}

/* Badger::Actor.inherited(klass): a class of Badger::Actor is defined. It
 * starts with its superclass's properties and signals, and registers its
 * type, of its superclass's fields. */
static mrb_value tb_script_actor_inherited(mrb_state *mrb, mrb_value self)
{
    tb_script *script = mrb->ud;
    mrb_value klass = mrb_nil_value();
    mrb_get_args(mrb, "C", &klass);
    mrb_value path = mrb_class_path(mrb, mrb_class_ptr(klass));
    if (mrb_nil_p(path))
    {
        mrb_raise(
            mrb, E_ARGUMENT_ERROR,
            "a class of Badger::Actor needs a name, as `class Ship < Badger::Actor` gives it");
    }
    mrb_value properties = tb_script_class_iv(mrb, self, TB_SCRIPT_PROPERTIES);
    mrb_value signals = tb_script_class_iv(mrb, self, TB_SCRIPT_SIGNALS);
    TB_ASSERT(mrb_hash_p(properties) && mrb_array_p(signals));
    mrb_iv_set(mrb, klass, mrb_intern_lit(mrb, TB_SCRIPT_PROPERTIES),
               mrb_hash_dup(mrb, properties));
    mrb_iv_set(mrb, klass, mrb_intern_lit(mrb, TB_SCRIPT_SIGNALS),
               mrb_ary_new_from_values(mrb, RARRAY_LEN(signals), RARRAY_PTR(signals)));
    if (script->registry == NULL)
    {
        return mrb_nil_value();
    }
    const char *name = RSTRING_CSTR(mrb, path);
    tb_data_type *type = NULL;
    const tb_data_type_info info = {
        .name = name, .role = TB_DATA_ROLE_STRUCT, .origin = "script", .doc = NULL};
    tb_data_result defined = tb_data_define_type(script->registry, &info, &type);
    if (defined != TB_DATA_OK)
    {
        mrb_raisef(mrb, E_TYPE_ERROR, "the type registry refuses the class %s: %s", name,
                   tb_data_result_name(defined));
    }
    const tb_data_type *parent = tb_script_class_type(mrb, self);
    const size_t fields = parent == NULL ? 0 : tb_data_field_count(parent);
    for (size_t index = 0; index < fields; index++)
    {
        tb_data_field_info field = {0};
        tb_data_field_describe(parent, index, &field);
        tb_data_result added = tb_data_add_field(type, &field);
        /* The superclass's fields were accepted once, and are accepted again. */
        TB_ASSERT(added == TB_DATA_OK);
        (void)added;
    }
    mrb_iv_set(mrb, klass, mrb_intern_lit(mrb, TB_SCRIPT_TYPE), mrb_cptr_value(mrb, type));
    return mrb_nil_value();
}

/* The keywords of property, in this order. */
enum
{
    TB_SCRIPT_OPTION_DEFAULT,
    TB_SCRIPT_OPTION_MIN,
    TB_SCRIPT_OPTION_MAX,
    TB_SCRIPT_OPTION_CHOICES,
    TB_SCRIPT_OPTION_DOC,
    TB_SCRIPT_OPTION_REQUIRED,
    TB_SCRIPT_OPTION_COUNT
};

/* Registers a property's field in the class's type, when it has one. */
static void tb_script_register_field(mrb_state *mrb, mrb_value klass, const char *name,
                                     const tb_script_kind *kind, mrb_value value, mrb_value choices,
                                     const mrb_value *options)
{
    tb_data_type *type = tb_script_class_type(mrb, klass);
    if (type == NULL)
    {
        return;
    }
    const char *choice_names[TB_SCRIPT_MOST_CHOICES] = {0};
    const size_t choice_count = mrb_array_p(choices) ? (size_t)RARRAY_LEN(choices) : 0;
    for (size_t index = 0; index < choice_count; index++)
    {
        choice_names[index] = tb_script_symbol_text(mrb, mrb_symbol(RARRAY_PTR(choices)[index]));
    }
    mrb_value json = tb_script_default_json(mrb, kind, value);
    tb_data_field_info field = {.name = name, .kind = kind->kind};
    field.default_json = RSTRING_CSTR(mrb, json);
    field.doc = mrb_string_p(options[TB_SCRIPT_OPTION_DOC])
                    ? RSTRING_CSTR(mrb, options[TB_SCRIPT_OPTION_DOC])
                    : NULL;
    field.requirement =
        mrb_true_p(options[TB_SCRIPT_OPTION_REQUIRED]) ? TB_DATA_REQUIRED : TB_DATA_OPTIONAL;
    if (!mrb_undef_p(options[TB_SCRIPT_OPTION_MIN]))
    {
        field.flags |= TB_DATA_FIELD_MINIMUM;
        field.minimum = mrb_float(options[TB_SCRIPT_OPTION_MIN]);
    }
    if (!mrb_undef_p(options[TB_SCRIPT_OPTION_MAX]))
    {
        field.flags |= TB_DATA_FIELD_MAXIMUM;
        field.maximum = mrb_float(options[TB_SCRIPT_OPTION_MAX]);
    }
    field.choices = choice_count > 0 ? choice_names : NULL;
    field.choice_count = choice_count;
    tb_data_result added = tb_data_add_field(type, &field);
    if (added != TB_DATA_OK)
    {
        mrb_raisef(mrb, E_ARGUMENT_ERROR, "the type registry refuses the property %s: %s", name,
                   tb_data_result_name(added));
    }
}

/* Checks a property's keywords against its kind, and makes min and max Floats. */
static void tb_script_check_options(mrb_state *mrb, const tb_script_kind *kind, mrb_value *options)
{
    const bool has_range =
        !mrb_undef_p(options[TB_SCRIPT_OPTION_MIN]) || !mrb_undef_p(options[TB_SCRIPT_OPTION_MAX]);
    if (has_range && !tb_script_kind_has_numbers(kind))
    {
        mrb_raisef(mrb, E_ARGUMENT_ERROR, "a %s has no range", kind->name);
    }
    if (!mrb_undef_p(options[TB_SCRIPT_OPTION_MIN]))
    {
        options[TB_SCRIPT_OPTION_MIN] = tb_script_number(mrb, options[TB_SCRIPT_OPTION_MIN], "min");
    }
    if (!mrb_undef_p(options[TB_SCRIPT_OPTION_MAX]))
    {
        options[TB_SCRIPT_OPTION_MAX] = tb_script_number(mrb, options[TB_SCRIPT_OPTION_MAX], "max");
    }
    if (!mrb_undef_p(options[TB_SCRIPT_OPTION_CHOICES]) && kind->kind != TB_DATA_KIND_ENUM)
    {
        mrb_raisef(mrb, E_ARGUMENT_ERROR, "a %s has no choices", kind->name);
    }
    if (mrb_undef_p(options[TB_SCRIPT_OPTION_CHOICES]) && kind->kind == TB_DATA_KIND_ENUM)
    {
        mrb_raise(mrb, E_ARGUMENT_ERROR, "an enum needs its choices");
    }
    mrb_value doc = options[TB_SCRIPT_OPTION_DOC];
    if (!mrb_undef_p(doc) && !mrb_nil_p(doc) && !mrb_string_p(doc))
    {
        mrb_raisef(mrb, E_TYPE_ERROR, "a property's doc is a String, not %!v", doc);
    }
    mrb_value required = options[TB_SCRIPT_OPTION_REQUIRED];
    if (mrb_undef_p(required) || mrb_false_p(required))
    {
        return;
    }
    if (!mrb_true_p(required))
    {
        mrb_raisef(mrb, E_TYPE_ERROR, "required is true or false, not %!v", required);
    }
    if (!tb_script_kind_is_text(kind))
    {
        mrb_raisef(mrb, E_ARGUMENT_ERROR, "a %s cannot be required: its default will do",
                   kind->name);
    }
}

/* Badger::Actor.property(name, kind, default:, min:, max:, choices:, doc:,
 * required:): declares a property, with a reader and a writer. */
static mrb_value tb_script_actor_property(mrb_state *mrb, mrb_value self)
{
    const mrb_sym keywords[TB_SCRIPT_OPTION_COUNT] = {
        mrb_intern_lit(mrb, "default"), mrb_intern_lit(mrb, "min"),
        mrb_intern_lit(mrb, "max"),     mrb_intern_lit(mrb, "choices"),
        mrb_intern_lit(mrb, "doc"),     mrb_intern_lit(mrb, "required")};
    mrb_value options[TB_SCRIPT_OPTION_COUNT] = {0};
    mrb_kwargs kwargs = {TB_SCRIPT_OPTION_COUNT, 0, keywords, options, NULL};
    mrb_sym name = 0;
    mrb_sym kind_name = 0;
    mrb_get_args(mrb, "nn:", &name, &kind_name, &kwargs);

    mrb_value properties = tb_script_class_iv(mrb, self, TB_SCRIPT_PROPERTIES);
    struct RClass *actor = mrb_class_get_under(mrb, mrb_module_get(mrb, "Badger"), "Actor");
    if (!mrb_hash_p(properties) || mrb_class_ptr(self) == actor)
    {
        mrb_raise(mrb, E_TYPE_ERROR, "properties are declared in a class of Badger::Actor");
    }
    const char *text = tb_script_symbol_text(mrb, name);
    if (!tb_script_valid_property_name(text))
    {
        mrb_raisef(mrb, E_ARGUMENT_ERROR,
                   "a property's name is a-z, 0-9 and _, from a letter, not %n", name);
    }
    if (!mrb_nil_p(mrb_hash_get(mrb, properties, mrb_symbol_value(name))))
    {
        mrb_raisef(mrb, E_ARGUMENT_ERROR, "the property %n is declared already", name);
    }
    const tb_script_kind *kind = tb_script_kind_named(tb_script_symbol_text(mrb, kind_name));
    if (kind == NULL)
    {
        mrb_raisef(mrb, E_ARGUMENT_ERROR,
                   "not a kind of property: %n (bool, int, float, string, enum, vec2, vec3, "
                   "vec4, color, resource, scene or actor)",
                   kind_name);
    }
    tb_script_check_options(mrb, kind, options);
    mrb_value choices = kind->kind == TB_DATA_KIND_ENUM
                            ? tb_script_choices(mrb, options[TB_SCRIPT_OPTION_CHOICES])
                            : mrb_nil_value();
    mrb_value value = tb_script_default(mrb, kind, options[TB_SCRIPT_OPTION_DEFAULT], choices);
    tb_script_register_field(mrb, self, text, kind, value, choices, options);

    const mrb_value declared[2] = {mrb_symbol_value(kind_name), value};
    mrb_hash_set(mrb, properties, mrb_symbol_value(name),
                 mrb_ary_new_from_values(mrb, 2, declared));
    mrb_value symbol = mrb_symbol_value(name);
    (void)mrb_funcall_argv(mrb, self, mrb_intern_lit(mrb, "attr_accessor"), 1, &symbol);
    return symbol;
}

static mrb_value tb_script_define_body(mrb_state *mrb, void *userdata)
{
    (void)userdata;
    struct RClass *badger = mrb_module_get(mrb, "Badger");
    struct RClass *actor = mrb_define_class_under(mrb, badger, "Actor", mrb->object_class);
    mrb_define_class_method(mrb, actor, "inherited", tb_script_actor_inherited, MRB_ARGS_REQ(1));
    mrb_define_class_method(mrb, actor, "property", tb_script_actor_property, MRB_ARGS_ANY());
    return mrb_nil_value();
}

tb_script_result tb_script_actor_define(tb_script *script)
{
    mrb_state *mrb = script->mrb;
    mrb_bool raised = FALSE;
    mrb_value exception = mrb_protect_error(mrb, tb_script_define_body, NULL, &raised);
    if (raised)
    {
        mrb->exc = mrb_obj_ptr(exception);
        return tb_script_fail_raised(script);
    }
    return tb_script_run(script, TB_SCRIPT_PRELUDE_NAME, tb_script_prelude,
                         sizeof(tb_script_prelude) - 1, false);
}

/* ---------------------------------------------------------------------------
 * Instances.
 * ------------------------------------------------------------------------- */

/* Calls body under protection, and records what it raised. */
static tb_script_result tb_script_protect(tb_script *script, mrb_protect_error_func *body,
                                          void *job)
{
    mrb_state *mrb = script->mrb;
    int arena = mrb_gc_arena_save(mrb);
    tb_script_clear_error(script);
    mrb_bool raised = FALSE;
    mrb_value exception = mrb_protect_error(mrb, body, job, &raised);
    tb_script_result result = TB_SCRIPT_OK;
    if (raised)
    {
        mrb->exc = mrb_obj_ptr(exception);
        result = tb_script_fail_raised(script);
    }
    mrb_gc_arena_restore(mrb, arena);
    return result;
}

/* The class a full name names, "Ship" or "Enemy::Turret"; NULL for none. */
static struct RClass *tb_script_find_class(mrb_state *mrb, const char *name)
{
    struct RClass *outer = mrb->object_class;
    size_t start = 0;
    const size_t length = tb_str_length(name);
    while (start <= length)
    {
        size_t end = tb_str_find(name, start, length, "::");
        if (end == TB_STR_NOT_FOUND)
        {
            end = length;
        }
        if (end == start)
        {
            return NULL;
        }
        mrb_sym part = mrb_intern(mrb, name + start, end - start);
        if (!mrb_const_defined_at(mrb, mrb_obj_value(outer), part))
        {
            return NULL;
        }
        mrb_value found = mrb_const_get(mrb, mrb_obj_value(outer), part);
        if (!mrb_class_p(found) && !mrb_module_p(found))
        {
            return NULL;
        }
        outer = mrb_class_ptr(found);
        start = end + 2;
    }
    return outer;
}

static bool tb_script_is_actor_class(mrb_state *mrb, const struct RClass *klass)
{
    struct RClass *actor = mrb_class_get_under(mrb, mrb_module_get(mrb, "Badger"), "Actor");
    if (klass == actor || klass->tt != MRB_TT_CLASS)
    {
        return false;
    }
    for (const struct RClass *above = klass->super; above != NULL; above = above->super)
    {
        if (above == actor)
        {
            return true;
        }
    }
    return false;
}

/* A property's value from the actor's checked node, of the property's kind. */
static mrb_value tb_script_node_value(mrb_state *mrb, const tb_script_kind *kind,
                                      const tb_data_node *node, mrb_sym name)
{
    const tb_data_shape shape = tb_data_node_shape(node);
    if (kind->kind == TB_DATA_KIND_BOOL && shape == TB_DATA_BOOL)
    {
        return mrb_bool_value(tb_data_bool(node));
    }
    if (kind->kind == TB_DATA_KIND_INT && shape == TB_DATA_NUMBER)
    {
        return mrb_int_value(mrb, (mrb_int)tb_data_int(node));
    }
    if (kind->kind == TB_DATA_KIND_FLOAT && shape == TB_DATA_NUMBER)
    {
        return mrb_float_value(mrb, tb_data_float(node));
    }
    if ((tb_script_kind_is_text(kind) || kind->kind == TB_DATA_KIND_ENUM) &&
        shape == TB_DATA_STRING)
    {
        size_t length = 0;
        const char *text = tb_data_string(node, &length);
        if (kind->kind == TB_DATA_KIND_ENUM)
        {
            return mrb_symbol_value(mrb_intern(mrb, text, length));
        }
        return mrb_str_new(mrb, text, (mrb_int)length);
    }
    double numbers[4] = {0};
    if (kind->numbers > 0 && tb_data_floats(node, numbers, kind->numbers))
    {
        mrb_value array = mrb_ary_new_capa(mrb, (mrb_int)kind->numbers);
        for (size_t index = 0; index < kind->numbers; index++)
        {
            mrb_ary_push(mrb, array, mrb_float_value(mrb, numbers[index]));
        }
        return array;
    }
    mrb_raisef(mrb, E_TYPE_ERROR, "the property %n holds no %s", name, kind->name);
}

/* A property's default, as an instance's own: a String or an Array is
 * copied, so that changing one instance's changes no other's. */
static mrb_value tb_script_default_copy(mrb_state *mrb, mrb_value value)
{
    if (mrb_string_p(value) || mrb_array_p(value))
    {
        return mrb_obj_dup(mrb, value);
    }
    return value;
}

typedef struct tb_script_create_job
{
    const tb_script_instance_config *config;
    bool not_found;
    mrb_value kept;
} tb_script_create_job;

typedef struct tb_script_fill
{
    mrb_value object;
    const tb_data_node *properties;
} tb_script_fill;

/* Sets one declared property of a new instance. */
static int tb_script_fill_property(mrb_state *mrb, mrb_value key, mrb_value declared, void *data)
{
    const tb_script_fill *fill = data;
    const mrb_sym name = mrb_symbol(key);
    const tb_script_kind *kind =
        tb_script_kind_named(tb_script_symbol_text(mrb, mrb_symbol(RARRAY_PTR(declared)[0])));
    TB_ASSERT(kind != NULL);
    const char *text = tb_script_symbol_text(mrb, name);
    const tb_data_node *node =
        fill->properties == NULL ? NULL : tb_data_get(fill->properties, text);
    mrb_value value = node != NULL ? tb_script_node_value(mrb, kind, node, name)
                                   : tb_script_default_copy(mrb, RARRAY_PTR(declared)[1]);
    mrb_value ivar = mrb_str_new_lit(mrb, "@");
    mrb_str_cat_cstr(mrb, ivar, text);
    mrb_iv_set(mrb, fill->object, mrb_intern_str(mrb, ivar), value);
    return 0;
}

static mrb_value tb_script_create_body(mrb_state *mrb, void *userdata)
{
    tb_script_create_job *job = userdata;
    struct RClass *klass = tb_script_find_class(mrb, job->config->class_name);
    if (klass == NULL || !tb_script_is_actor_class(mrb, klass))
    {
        job->not_found = true;
        mrb_raisef(mrb, E_NAME_ERROR, "no class of Badger::Actor is named %s",
                   job->config->class_name);
    }
    mrb_value object = mrb_obj_value(mrb_obj_alloc(mrb, MRB_TT_OBJECT, klass));
    const mrb_value kept[2] = {object, mrb_ary_new(mrb)};
    job->kept = mrb_ary_new_from_values(mrb, 2, kept);
    mrb_gc_register(mrb, job->kept);
    const char *id = job->config->id == NULL ? "" : job->config->id;
    mrb_iv_set(mrb, object, mrb_intern_lit(mrb, "@id"), mrb_str_new_cstr(mrb, id));
    tb_script_fill fill = {object, job->config->properties};
    mrb_value properties = tb_script_class_iv(mrb, mrb_obj_value(klass), TB_SCRIPT_PROPERTIES);
    mrb_hash_foreach(mrb, mrb_hash_ptr(properties), tb_script_fill_property, &fill);
    (void)mrb_funcall_argv(mrb, object, mrb_intern_lit(mrb, "initialize"), 0, NULL);
    return mrb_nil_value();
}

tb_script_result tb_script_instance_create(tb_script *script,
                                           const tb_script_instance_config *config,
                                           tb_script_instance **instance)
{
    TB_ASSERT(script != NULL && config != NULL && instance != NULL);
    *instance = NULL;
    tb_script_clear_error(script);
    if (config->class_name == NULL)
    {
        return tb_script_fail(script, TB_SCRIPT_INVALID, "ArgumentError",
                              "an instance needs its class's name", "", 0, "");
    }
    tb_script_create_job job = {config, false, mrb_nil_value()};
    tb_script_result result = tb_script_protect(script, tb_script_create_body, &job);
    if (result != TB_SCRIPT_OK)
    {
        if (!mrb_nil_p(job.kept))
        {
            mrb_gc_unregister(script->mrb, job.kept);
        }
        if (job.not_found)
        {
            script->error.result = TB_SCRIPT_NOT_FOUND;
            result = TB_SCRIPT_NOT_FOUND;
        }
        return result;
    }
    tb_script_instance *made = TB_NEW(tb_script_instance);
    made->script = script;
    made->kept = job.kept;
    made->object = RARRAY_PTR(job.kept)[0];
    made->handlers = RARRAY_PTR(job.kept)[1];
    made->id = tb_str_dup(NULL, config->id == NULL ? "" : config->id);
    made->next = script->instances;
    if (script->instances != NULL)
    {
        script->instances->previous = made;
    }
    script->instances = made;
    *instance = made;
    return TB_SCRIPT_OK;
}

void tb_script_instance_destroy(tb_script_instance *instance)
{
    if (instance == NULL)
    {
        return;
    }
    tb_script *script = instance->script;
    mrb_state *mrb = script->mrb;
    for (mrb_int index = 0; index < RARRAY_LEN(instance->handlers); index++)
    {
        tb_script_handler *handler = mrb_data_check_get_ptr(
            mrb, RARRAY_PTR(instance->handlers)[index], &tb_script_handler_type);
        TB_ASSERT(handler != NULL);
        handler->instance = NULL;
    }
    mrb_gc_unregister(mrb, instance->kept);
    tb_str_free(NULL, instance->id);
    if (instance->previous != NULL)
    {
        instance->previous->next = instance->next;
    }
    else
    {
        script->instances = instance->next;
    }
    if (instance->next != NULL)
    {
        instance->next->previous = instance->previous;
    }
    tb_free(instance);
}

void tb_script_actor_release(tb_script *script)
{
    while (script->instances != NULL)
    {
        tb_script_instance_destroy(script->instances);
    }
}

typedef struct tb_script_read_job
{
    mrb_value object;
    const char *property;
    double *values;
    size_t count;
    bool read;
} tb_script_read_job;

static bool tb_script_number_of(mrb_value value, double *number)
{
    if (mrb_integer_p(value))
    {
        *number = (double)mrb_integer(value);
        return true;
    }
    if (mrb_float_p(value))
    {
        *number = mrb_float(value);
        return true;
    }
    return false;
}

static mrb_value tb_script_read_body(mrb_state *mrb, void *userdata)
{
    tb_script_read_job *job = userdata;
    mrb_value name = mrb_str_new_lit(mrb, "@");
    mrb_str_cat_cstr(mrb, name, job->property);
    const mrb_value value = mrb_iv_get(mrb, job->object, mrb_intern_str(mrb, name));
    if (job->count == 1)
    {
        job->read = tb_script_number_of(value, &job->values[0]);
        return mrb_nil_value();
    }
    if (!mrb_array_p(value) || RARRAY_LEN(value) != (mrb_int)job->count)
    {
        return mrb_nil_value();
    }
    double numbers[TB_SCRIPT_MOST_NUMBERS] = {0};
    for (size_t index = 0; index < job->count; index++)
    {
        if (!tb_script_number_of(RARRAY_PTR(value)[index], &numbers[index]))
        {
            return mrb_nil_value();
        }
    }
    for (size_t index = 0; index < job->count; index++)
    {
        job->values[index] = numbers[index];
    }
    job->read = true;
    return mrb_nil_value();
}

bool tb_script_instance_floats(tb_script_instance *instance, const char *property, double *values,
                               size_t count)
{
    TB_ASSERT(instance != NULL && property != NULL && values != NULL && count > 0);
    if (count > TB_SCRIPT_MOST_NUMBERS)
    {
        return false;
    }
    tb_script_read_job job = {instance->object, property, values, count, false};
    mrb_state *mrb = instance->script->mrb;
    const int arena = mrb_gc_arena_save(mrb);
    mrb_bool raised = FALSE;
    (void)mrb_protect_error(mrb, tb_script_read_body, &job, &raised);
    mrb->exc = NULL;
    mrb_gc_arena_restore(mrb, arena);
    return !raised && job.read;
}

const char *tb_script_instance_id(const tb_script_instance *instance)
{
    TB_ASSERT(instance != NULL);
    return instance->id;
}

tb_script *tb_script_instance_state(const tb_script_instance *instance)
{
    TB_ASSERT(instance != NULL);
    return instance->script;
}

/* ---------------------------------------------------------------------------
 * Hooks.
 * ------------------------------------------------------------------------- */

typedef enum tb_script_hook_arguments
{
    TB_SCRIPT_HOOK_NONE,
    TB_SCRIPT_HOOK_SECONDS,
    TB_SCRIPT_HOOK_INPUT
} tb_script_hook_arguments;

typedef struct tb_script_hook_job
{
    mrb_value object;
    const char *hook;
    tb_script_hook_arguments arguments;
    double seconds;
    const char *action;
    const double *values;
    size_t count;
} tb_script_hook_job;

static mrb_value tb_script_input_value(mrb_state *mrb, const double *values, size_t count)
{
    if (count == 0)
    {
        return mrb_true_value();
    }
    if (count == 1)
    {
        return mrb_float_value(mrb, values[0]);
    }
    mrb_value array = mrb_ary_new_capa(mrb, (mrb_int)count);
    for (size_t index = 0; index < count; index++)
    {
        mrb_ary_push(mrb, array, mrb_float_value(mrb, values[index]));
    }
    return array;
}

static mrb_value tb_script_hook_body(mrb_state *mrb, void *userdata)
{
    const tb_script_hook_job *job = userdata;
    const mrb_sym hook = mrb_intern_cstr(mrb, job->hook);
    if (!mrb_respond_to(mrb, job->object, hook))
    {
        return mrb_nil_value();
    }
    mrb_value arguments[2] = {mrb_nil_value(), mrb_nil_value()};
    mrb_int count = 0;
    if (job->arguments == TB_SCRIPT_HOOK_SECONDS)
    {
        arguments[0] = mrb_float_value(mrb, job->seconds);
        count = 1;
    }
    else if (job->arguments == TB_SCRIPT_HOOK_INPUT)
    {
        arguments[0] = mrb_symbol_value(mrb_intern_cstr(mrb, job->action));
        arguments[1] = tb_script_input_value(mrb, job->values, job->count);
        count = 2;
    }
    return mrb_funcall_argv(mrb, job->object, hook, count, arguments);
}

static tb_script_result tb_script_hook(tb_script_instance *instance, tb_script_hook_job *job)
{
    TB_ASSERT(instance != NULL);
    job->object = instance->object;
    return tb_script_protect(instance->script, tb_script_hook_body, job);
}

tb_script_result tb_script_instance_ready(tb_script_instance *instance)
{
    tb_script_hook_job job = {0};
    job.hook = "ready";
    return tb_script_hook(instance, &job);
}

tb_script_result tb_script_instance_update(tb_script_instance *instance, double seconds)
{
    tb_script_hook_job job = {0};
    job.hook = "update";
    job.arguments = TB_SCRIPT_HOOK_SECONDS;
    job.seconds = seconds;
    return tb_script_hook(instance, &job);
}

tb_script_result tb_script_instance_fixed_update(tb_script_instance *instance, double seconds)
{
    tb_script_hook_job job = {0};
    job.hook = "fixed_update";
    job.arguments = TB_SCRIPT_HOOK_SECONDS;
    job.seconds = seconds;
    return tb_script_hook(instance, &job);
}

tb_script_result tb_script_instance_input(tb_script_instance *instance, const char *action,
                                          const double *values, size_t count)
{
    TB_ASSERT(action != NULL && (values != NULL || count == 0));
    tb_script_hook_job job = {0};
    job.hook = "on_input";
    job.arguments = TB_SCRIPT_HOOK_INPUT;
    job.action = action;
    job.values = values;
    job.count = count;
    return tb_script_hook(instance, &job);
}

tb_script_result tb_script_instance_exit(tb_script_instance *instance)
{
    tb_script_hook_job job = {0};
    job.hook = "exit";
    return tb_script_hook(instance, &job);
}

/* ---------------------------------------------------------------------------
 * Signals.
 * ------------------------------------------------------------------------- */

/* The body of a C handler's proc: calls the C function, while its instance lives. */
static mrb_value tb_script_handler_call(mrb_state *mrb, mrb_value self)
{
    (void)self;
    tb_script_handler *handler =
        mrb_data_check_get_ptr(mrb, mrb_proc_cfunc_env_get(mrb, 0), &tb_script_handler_type);
    if (handler != NULL && handler->instance != NULL)
    {
        handler->function(handler->context, handler->instance,
                          tb_script_symbol_text(mrb, handler->signal));
    }
    return mrb_nil_value();
}

typedef struct tb_script_signal_job
{
    tb_script_instance *instance;
    const char *signal;
    tb_script_signal_function *function;
    void *context;
} tb_script_signal_job;

static mrb_value tb_script_connect_body(mrb_state *mrb, void *userdata)
{
    const tb_script_signal_job *job = userdata;
    mrb_value signal = mrb_symbol_value(mrb_intern_cstr(mrb, job->signal));
    /* The data object comes first, empty, so that nothing leaks if a later
     * allocation raises: the garbage collector releases it, and what it holds. */
    struct RData *data =
        mrb_data_object_alloc(mrb, mrb->object_class, NULL, &tb_script_handler_type);
    tb_script_handler *handler = mrb_malloc(mrb, sizeof(*handler));
    *handler = (tb_script_handler){job->function, job->context, job->instance, mrb_symbol(signal)};
    data->data = handler;
    const mrb_value environment[1] = {mrb_obj_value(data)};
    struct RProc *proc = mrb_proc_new_cfunc_with_env(mrb, tb_script_handler_call, 1, environment);
    (void)mrb_funcall_with_block(mrb, job->instance->object, mrb_intern_lit(mrb, "connect"), 1,
                                 &signal, mrb_obj_value(proc));
    mrb_ary_push(mrb, job->instance->handlers, mrb_obj_value(data));
    return mrb_nil_value();
}

tb_script_result tb_script_instance_connect(tb_script_instance *instance, const char *signal,
                                            tb_script_signal_function *function, void *context)
{
    TB_ASSERT(instance != NULL && signal != NULL && function != NULL);
    tb_script_signal_job job = {instance, signal, function, context};
    return tb_script_protect(instance->script, tb_script_connect_body, &job);
}

static mrb_value tb_script_emit_body(mrb_state *mrb, void *userdata)
{
    const tb_script_signal_job *job = userdata;
    mrb_value signal = mrb_symbol_value(mrb_intern_cstr(mrb, job->signal));
    return mrb_funcall_argv(mrb, job->instance->object, mrb_intern_lit(mrb, "emit"), 1, &signal);
}

tb_script_result tb_script_instance_emit(tb_script_instance *instance, const char *signal)
{
    TB_ASSERT(instance != NULL && signal != NULL);
    tb_script_signal_job job = {instance, signal, NULL, NULL};
    return tb_script_protect(instance->script, tb_script_emit_body, &job);
}
