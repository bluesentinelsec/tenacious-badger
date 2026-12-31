/* badger/script.h, Ruby defined in C: classes whose methods are C
 * functions, defined in a state now (tb_script_define_class()), or by a
 * native library of a registry that a script requires by name. A library
 * is defined once in a state that requires it and in no other; a name of
 * nothing is a LoadError that names it; a library a state holds is not
 * removed, and one added again is what states made afterwards find. A
 * method's arguments are converted, its errors raised as Ruby errors, and
 * the C object an instance wraps released with it. */
#include "badger/test.h"

#include "badger/memory.h"
#include "badger/script.h"
#include "badger/str.h"
#include "badger/vfs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define WEATHER "github.com/someone/weather"

/* Whether a sentence holds some words. */
static bool mentions(const char *sentence, const char *words)
{
    return tb_str_find(sentence, 0, TB_STR_END, words) != TB_STR_NOT_FOUND;
}

/* ---------------------------------------------------------------------------
 * A library: Weather::Station, a station in C, and Weather::Error.
 * ------------------------------------------------------------------------- */

/* What the library's functions count, for the cases to read. */
typedef struct weather_counts
{
    int defines;
    int releases;
    /* The version its define gives: what `Weather::Station.version` returns. */
    int64_t version;
} weather_counts;

typedef struct station
{
    char name[32];
    double reading;
} station;

/* Weather::Station.new(name, reading). */
static void station_initialize(tb_script_call *call, void *context)
{
    const char *name = NULL;
    size_t length = 0;
    double reading = 0.0;

    (void)context;
    if (!tb_script_call_string(call, 0, &name, &length) || !tb_script_call_float(call, 1, &reading))
    {
        return;
    }
    if (length == 0 || length >= sizeof(((station *)NULL)->name))
    {
        tb_script_call_raise(call, "Weather::Error", "a station's name is 1 to 31 bytes");
        return;
    }
    station *made = (station *)tb_calloc(1, sizeof(*made));
    for (size_t index = 0; index < length; index++)
    {
        made->name[index] = name[index];
    }
    made->reading = reading;
    TB_TEST_EXPECT(tb_script_call_set_object(call, made));
    /* An instance wraps one object. */
    TB_TEST_EXPECT(!tb_script_call_set_object(call, made));
}

/* station.reading → Float. */
static void station_reading(tb_script_call *call, void *context)
{
    const station *self = (const station *)tb_script_call_object(call);

    (void)context;
    tb_script_return_float(call, self->reading);
}

/* station.name → String. */
static void station_name(tb_script_call *call, void *context)
{
    const station *self = (const station *)tb_script_call_object(call);

    (void)context;
    tb_script_return_string(call, self->name, tb_str_length(self->name));
}

/* station.add(days) → Integer: the days, plus one. */
static void station_add(tb_script_call *call, void *context)
{
    int64_t days = 0;

    (void)context;
    if (!tb_script_call_integer(call, 0, &days))
    {
        return;
    }
    tb_script_return_integer(call, days + 1);
}

/* station.calm?(flag) → the flag, negated. */
static void station_calm(tb_script_call *call, void *context)
{
    bool flag = false;

    (void)context;
    if (!tb_script_call_bool(call, 0, &flag))
    {
        return;
    }
    tb_script_return_bool(call, !flag);
}

/* station.fail(kind): raises Weather::Error for 0, Badger::Error for 1,
 * and names a class of no error for 2. */
static void station_fail(tb_script_call *call, void *context)
{
    int64_t kind = 0;

    (void)context;
    if (!tb_script_call_integer(call, 0, &kind))
    {
        return;
    }
    if (kind == 0)
    {
        tb_script_call_raise(call, "Weather::Error", "the station is down");
    }
    else if (kind == 1)
    {
        tb_script_call_raise(call, NULL, "the engine failed");
    }
    else
    {
        tb_script_call_raise(call, "Weather::Station", "a station is no error");
    }
    /* The first exception is the one raised; a value given after it is not. */
    tb_script_call_raise(call, NULL, "a second error");
    tb_script_return_integer(call, 7);
}

/* Weather::Station.version → Integer: the library's. */
static void station_version(tb_script_call *call, void *context)
{
    const weather_counts *counts = (const weather_counts *)context;

    tb_script_return_integer(call, counts->version);
}

/* Weather::Station.object? → whether the receiver, the class, wraps one. */
static void station_has_object(tb_script_call *call, void *context)
{
    (void)context;
    tb_script_return_bool(call, tb_script_call_object(call) != NULL);
}

static void station_release(void *object, void *context)
{
    weather_counts *counts = (weather_counts *)context;

    counts->releases++;
    tb_free(object);
}

static const tb_script_method station_methods[] = {
    {.name = "initialize", .function = station_initialize, .arguments = 2},
    {.name = "reading", .function = station_reading},
    {.name = "name", .function = station_name},
    {.name = "add", .function = station_add, .arguments = 1},
    {.name = "calm?", .function = station_calm, .arguments = 1},
    {.name = "fail", .function = station_fail, .arguments = 1},
    {.name = "version", .function = station_version, .singleton = true},
    {.name = "object?", .function = station_has_object, .singleton = true},
};

static tb_script_result weather_define(tb_script *script, void *context)
{
    weather_counts *counts = (weather_counts *)context;

    counts->defines++;
    const tb_script_result result = tb_script_define_error(script, "Weather::Error");
    if (result != TB_SCRIPT_OK)
    {
        return result;
    }
    return tb_script_define_class(script,
                                  TB_TEMPORARY(tb_script_class, .name = "Weather::Station",
                                               .methods = station_methods,
                                               .method_count = TB_TEST_COUNT_OF(station_methods),
                                               .release = station_release, .context = counts));
}

/* ---------------------------------------------------------------------------
 * States.
 * ------------------------------------------------------------------------- */

typedef struct native_case
{
    tb_vfs *vfs;
    tb_script_libraries *libraries;
    weather_counts counts;
} native_case;

static void open_case(native_case *made)
{
    *made = TB_LITERAL(native_case){.vfs = tb_vfs_create(NULL),
                                    .libraries = tb_script_libraries_create()};
    made->counts.version = 1;
    TB_TEST_REQUIRE_UINT(
        tb_script_libraries_add(made->libraries,
                                TB_TEMPORARY(tb_script_library, .name = WEATHER,
                                             .define = weather_define, .context = &made->counts)),
        ==, TB_SCRIPT_OK);
}

static void close_case(native_case *made)
{
    tb_script_libraries_destroy(made->libraries);
    tb_vfs_destroy(made->vfs);
}

/* A state over the case's VFS, that finds the case's libraries, or none. */
static tb_script *open_state(const native_case *made, bool with_libraries)
{
    tb_script_config config = TB_SCRIPT_CONFIG_INIT;
    tb_script *script = NULL;

    config.vfs = made->vfs;
    if (with_libraries)
    {
        config.libraries = made->libraries;
    }
    TB_TEST_REQUIRE_UINT(tb_script_create(&config, &script), ==, TB_SCRIPT_OK);
    return script;
}

/* Runs Ruby that raises when what it checks is false, and expects it not to. */
static void expect_ruby(tb_script *script, const char *source)
{
    const tb_script_result result =
        tb_script_eval(script, "(check)", source, tb_str_length(source));
    if (result != TB_SCRIPT_OK)
    {
        TB_TEST_CONTEXT("%s: %s: %s", source, tb_script_last_error(script)->class_name,
                        tb_script_last_error(script)->message);
    }
    TB_TEST_EXPECT_UINT(result, ==, TB_SCRIPT_OK);
}

/* ---------------------------------------------------------------------------
 * Cases.
 * ------------------------------------------------------------------------- */

/* A library registered is required by its name, and its class is made and
 * called from Ruby: each kind of argument given, each kind of value
 * returned. */
TB_TEST(script_native, a_library_registered_is_required_and_called)
{
    native_case made = {0};
    open_case(&made);
    tb_script *script = open_state(&made, true);

    expect_ruby(script, "required = require(\"" WEATHER "\")\n"
                        "if required != true\n"
                        "  raise(Badger::Error, \"the first require is true\")\n"
                        "end\n"
                        "station = Weather::Station.new(\"Seattle\", 12.5)\n"
                        "if station.reading != 12.5\n"
                        "  raise(Badger::Error, \"reading\")\n"
                        "end\n"
                        "if station.name != \"Seattle\"\n"
                        "  raise(Badger::Error, \"name\")\n"
                        "end\n"
                        "if station.add(41) != 42\n"
                        "  raise(Badger::Error, \"add\")\n"
                        "end\n"
                        "if station.calm?(false) != true\n"
                        "  raise(Badger::Error, \"calm?\")\n"
                        "end\n"
                        "if Weather::Station.version != 1\n"
                        "  raise(Badger::Error, \"version\")\n"
                        "end\n"
                        "if Weather::Station.object? != false\n"
                        "  raise(Badger::Error, \"a class wraps no object\")\n"
                        "end\n");
    /* An Integer is a Float where a Float is asked for. */
    expect_ruby(script, "if Weather::Station.new(\"Oslo\", 3).reading != 3.0\n"
                        "  raise(Badger::Error, \"an Integer as a Float\")\n"
                        "end\n");
    TB_TEST_EXPECT_INT(made.counts.defines, ==, 1);
    TB_TEST_EXPECT_UINT(tb_script_libraries_users(made.libraries, WEATHER), ==, 1);
    tb_script_destroy(script);
    /* Each instance's object is released with its state. */
    TB_TEST_EXPECT_INT(made.counts.releases, ==, 2);
    TB_TEST_EXPECT_UINT(tb_script_libraries_users(made.libraries, WEATHER), ==, 0);
    close_case(&made);
}

/* Required twice, from Ruby or from C, a library is defined once: the
 * second require is false, as a file's is. */
TB_TEST(script_native, a_library_required_twice_is_defined_once)
{
    native_case made = {0};
    open_case(&made);
    tb_script *script = open_state(&made, true);

    TB_TEST_EXPECT_UINT(tb_script_require(script, WEATHER), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_require(script, WEATHER), ==, TB_SCRIPT_OK);
    expect_ruby(script, "again = require(\"" WEATHER "\")\n"
                        "if again != false\n"
                        "  raise(Badger::Error, \"a second require is false\")\n"
                        "end\n");
    TB_TEST_EXPECT_INT(made.counts.defines, ==, 1);
    TB_TEST_EXPECT_UINT(tb_script_libraries_users(made.libraries, WEATHER), ==, 1);
    tb_script_destroy(script);
    close_case(&made);
}

/* A state that does not require a library does not have it, though it was
 * made with the registry that holds it; and its definitions are not run. */
TB_TEST(script_native, a_state_that_does_not_require_a_library_does_not_have_it)
{
    native_case made = {0};
    open_case(&made);
    tb_script *requiring = open_state(&made, true);
    tb_script *other = open_state(&made, true);

    TB_TEST_EXPECT_UINT(tb_script_require(requiring, WEATHER), ==, TB_SCRIPT_OK);
    expect_ruby(other, "if Object.const_defined?(:Weather)\n"
                       "  raise(Badger::Error, \"Weather is defined\")\n"
                       "end\n");
    TB_TEST_EXPECT_INT(made.counts.defines, ==, 1);
    TB_TEST_EXPECT_UINT(tb_script_libraries_users(made.libraries, WEATHER), ==, 1);
    /* Each state that requires it is defined in, once. */
    TB_TEST_EXPECT_UINT(tb_script_require(other, WEATHER), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_INT(made.counts.defines, ==, 2);
    TB_TEST_EXPECT_UINT(tb_script_libraries_users(made.libraries, WEATHER), ==, 2);
    tb_script_destroy(other);
    tb_script_destroy(requiring);
    close_case(&made);
}

/* A name of nothing, neither a library nor a file, is NOT_FOUND from C and
 * a LoadError in Ruby, that names what was asked, the file looked for, and
 * the libraries. A state given no libraries says so. */
TB_TEST(script_native, a_name_of_nothing_raises_with_the_name)
{
    native_case made = {0};
    open_case(&made);
    tb_script *script = open_state(&made, true);
    tb_script *without = open_state(&made, false);

    TB_TEST_EXPECT_UINT(tb_script_require(script, "github.com/nobody/nothing"), ==,
                        TB_SCRIPT_NOT_FOUND);
    const tb_script_error *error = tb_script_last_error(script);
    TB_TEST_EXPECT_STRING(error->class_name, ==, "LoadError");
    TB_TEST_EXPECT_STRING(error->message, ==,
                          "cannot load such file -- github.com/nobody/nothing (not found: no "
                          "script github.com/nobody/nothing.rb, and no native library of the "
                          "name is registered)");
    expect_ruby(script, "begin\n"
                        "  require(\"github.com/nobody/nothing\")\n"
                        "  raise(Badger::Error, \"it was found\")\n"
                        "rescue LoadError => error\n"
                        "  if !error.message.include?(\"github.com/nobody/nothing\")\n"
                        "    raise(Badger::Error, error.message)\n"
                        "  end\n"
                        "end\n");
    /* A state made without the registry finds no library of it. */
    TB_TEST_EXPECT_UINT(tb_script_require(without, WEATHER), ==, TB_SCRIPT_NOT_FOUND);
    TB_TEST_EXPECT(mentions(tb_script_last_error(without)->message, WEATHER));
    TB_TEST_EXPECT(mentions(tb_script_last_error(without)->message,
                            "the state was given no native libraries"));
    TB_TEST_EXPECT_INT(made.counts.defines, ==, 0);
    tb_script_destroy(without);
    tb_script_destroy(script);
    close_case(&made);
}

/* Reloading: a library a state holds is not removed; with the state gone it
 * is, and a library added again under the name is what the states made
 * afterwards define. */
TB_TEST(script_native, a_library_is_removed_once_no_state_holds_it_and_added_again)
{
    native_case made = {0};
    open_case(&made);
    tb_script *before = open_state(&made, true);

    TB_TEST_EXPECT_UINT(tb_script_require(before, WEATHER), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_libraries_remove(made.libraries, WEATHER), ==, TB_SCRIPT_IN_USE);
    TB_TEST_EXPECT_POINTER(tb_script_libraries_find(made.libraries, WEATHER), !=, NULL);
    tb_script_destroy(before);
    TB_TEST_EXPECT_UINT(tb_script_libraries_remove(made.libraries, WEATHER), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_UINT(tb_script_libraries_remove(made.libraries, WEATHER), ==,
                        TB_SCRIPT_NOT_FOUND);
    TB_TEST_EXPECT_UINT(tb_script_libraries_count(made.libraries), ==, 0);

    /* Gone, a state does not find it. */
    tb_script *between = open_state(&made, true);
    TB_TEST_EXPECT_UINT(tb_script_require(between, WEATHER), ==, TB_SCRIPT_NOT_FOUND);
    tb_script_destroy(between);

    /* Added again, as a module reloaded adds it: a new version. */
    made.counts.version = 2;
    TB_TEST_REQUIRE_UINT(
        tb_script_libraries_add(made.libraries,
                                TB_TEMPORARY(tb_script_library, .name = WEATHER,
                                             .define = weather_define, .context = &made.counts)),
        ==, TB_SCRIPT_OK);
    tb_script *after = open_state(&made, true);
    expect_ruby(after, "require(\"" WEATHER "\")\n"
                       "if Weather::Station.version != 2\n"
                       "  raise(Badger::Error, \"the new version\")\n"
                       "end\n");
    tb_script_destroy(after);
    close_case(&made);
}

/* A method's errors are Ruby's: an argument of another class is a
 * TypeError that names it and the method; a count of arguments not the
 * method's is an ArgumentError; tb_script_call_raise() raises the error
 * class named, which a script rescues, and the first one only; a class
 * that is no Badger::Error is a TypeError that names it. */
TB_TEST(script_native, a_methods_errors_are_raised_in_ruby)
{
    native_case made = {0};
    open_case(&made);
    tb_script *script = open_state(&made, true);

    TB_TEST_REQUIRE_UINT(tb_script_require(script, WEATHER), ==, TB_SCRIPT_OK);
    static const char wrong_class[] = "Weather::Station.new(\"Seattle\", 1.0).add(\"two\")";
    TB_TEST_EXPECT_UINT(tb_script_eval(script, "(check)", wrong_class, sizeof(wrong_class) - 1), ==,
                        TB_SCRIPT_RAISED);
    TB_TEST_EXPECT_STRING(tb_script_last_error(script)->class_name, ==, "TypeError");
    TB_TEST_EXPECT_STRING(tb_script_last_error(script)->message, ==,
                          "argument 1 of Weather::Station#add is String, not an Integer");

    static const char wrong_count[] = "Weather::Station.new(\"Seattle\")";
    TB_TEST_EXPECT_UINT(tb_script_eval(script, "(check)", wrong_count, sizeof(wrong_count) - 1), ==,
                        TB_SCRIPT_RAISED);
    TB_TEST_EXPECT_STRING(tb_script_last_error(script)->class_name, ==, "ArgumentError");
    TB_TEST_EXPECT(mentions(tb_script_last_error(script)->message,
                            "Weather::Station#initialize (given 1, expected 2)"));

    static const char nil_flag[] = "Weather::Station.new(\"Seattle\", 1.0).calm?(nil)";
    TB_TEST_EXPECT_UINT(tb_script_eval(script, "(check)", nil_flag, sizeof(nil_flag) - 1), ==,
                        TB_SCRIPT_RAISED);
    TB_TEST_EXPECT_STRING(tb_script_last_error(script)->class_name, ==, "TypeError");

    expect_ruby(script, "station = Weather::Station.new(\"Seattle\", 1.0)\n"
                        "begin\n"
                        "  station.fail(0)\n"
                        "  raise(StandardError, \"it did not raise\")\n"
                        "rescue Weather::Error => error\n"
                        "  if error.message != \"the station is down\"\n"
                        "    raise(StandardError, error.message)\n"
                        "  end\n"
                        "  if !error.is_a?(Badger::Error)\n"
                        "    raise(StandardError, \"a Weather::Error is a Badger::Error\")\n"
                        "  end\n"
                        "end\n"
                        "begin\n"
                        "  station.fail(1)\n"
                        "  raise(StandardError, \"it did not raise\")\n"
                        "rescue Badger::Error => error\n"
                        "  if error.class != Badger::Error\n"
                        "    raise(StandardError, \"Badger::Error itself\")\n"
                        "  end\n"
                        "end\n"
                        "begin\n"
                        "  Weather::Station.new(\"\", 1.0)\n"
                        "  raise(StandardError, \"it did not raise\")\n"
                        "rescue Weather::Error => error\n"
                        "  if !error.message.include?(\"1 to 31 bytes\")\n"
                        "    raise(StandardError, error.message)\n"
                        "  end\n"
                        "end\n");
    static const char not_an_error[] = "Weather::Station.new(\"Seattle\", 1.0).fail(2)";
    TB_TEST_EXPECT_UINT(tb_script_eval(script, "(check)", not_an_error, sizeof(not_an_error) - 1),
                        ==, TB_SCRIPT_RAISED);
    TB_TEST_EXPECT_STRING(tb_script_last_error(script)->class_name, ==, "TypeError");
    TB_TEST_EXPECT_STRING(tb_script_last_error(script)->message, ==,
                          "Weather::Station is no Badger::Error, raised by "
                          "Weather::Station#fail: a station is no error");
    tb_script_destroy(script);
    /* The four stations made; the two whose `initialize` raised were given
     * no object, and release none. */
    TB_TEST_EXPECT_INT(made.counts.releases, ==, 4);
    close_case(&made);
}

/* An instance a script no longer holds is collected, and its object
 * released then, not only with its state. */
TB_TEST(script_native, an_object_is_released_when_its_instance_is_collected)
{
    native_case made = {0};
    open_case(&made);
    tb_script *script = open_state(&made, true);

    TB_TEST_REQUIRE_UINT(tb_script_require(script, WEATHER), ==, TB_SCRIPT_OK);
    expect_ruby(script, "count = 0\n"
                        "while count < 100\n"
                        "  Weather::Station.new(\"Seattle\", 1.0)\n"
                        "  count = count + 1\n"
                        "end\n"
                        "GC.start\n");
    TB_TEST_EXPECT_INT(made.counts.releases, >, 0);
    tb_script_destroy(script);
    TB_TEST_EXPECT_INT(made.counts.releases, ==, 100);
    close_case(&made);
}

static tb_script_result define_badly(tb_script *script, void *context)
{
    (void)context;
    return tb_script_define_class(script, TB_TEMPORARY(tb_script_class, .name = "weather"));
}

/* A library whose definitions fail is a LoadError that says why; the state
 * holds it all the same, since it may have defined a part. */
TB_TEST(script_native, a_library_whose_definitions_fail_is_a_load_error)
{
    native_case made = {0};
    open_case(&made);
    TB_TEST_REQUIRE_UINT(
        tb_script_libraries_add(
            made.libraries, TB_TEMPORARY(tb_script_library, .name = "bad", .define = define_badly)),
        ==, TB_SCRIPT_OK);
    tb_script *script = open_state(&made, true);

    TB_TEST_EXPECT_UINT(tb_script_require(script, "bad"), ==, TB_SCRIPT_RAISED);
    TB_TEST_EXPECT_STRING(tb_script_last_error(script)->class_name, ==, "LoadError");
    TB_TEST_EXPECT_STRING(tb_script_last_error(script)->message, ==,
                          "cannot load such file -- bad (its definitions failed: weather: not a "
                          "constant path, such as Weather::Station)");
    TB_TEST_EXPECT_UINT(tb_script_libraries_users(made.libraries, "bad"), ==, 1);
    expect_ruby(script, "begin\n"
                        "  require(\"bad\")\n"
                        "rescue LoadError => error\n"
                        "  if !error.message.include?(\"not a constant path\")\n"
                        "    raise(Badger::Error, error.message)\n"
                        "  end\n"
                        "end\n");
    tb_script_destroy(script);
    close_case(&made);
}

static void nothing(tb_script_call *call, void *context)
{
    (void)call;
    (void)context;
}

/* A class is defined in a state with no registry: the primitive. What it
 * cannot define it refuses, and says why, defining nothing. */
TB_TEST(script_native, a_class_is_defined_in_a_state_and_refused_with_a_reason)
{
    native_case made = {0};
    open_case(&made);
    tb_script *script = open_state(&made, false);
    static const tb_script_method good[] = {{.name = "ping", .function = nothing}};
    static const tb_script_method bad_name[] = {{.name = "Ping", .function = nothing}};
    static const tb_script_method no_function[] = {{.name = "ping"}};
    static const tb_script_method too_many[] = {
        {.name = "ping", .function = nothing, .arguments = TB_SCRIPT_MOST_ARGUMENTS + 1}};

    TB_TEST_EXPECT_UINT(
        tb_script_define_class(script, TB_TEMPORARY(tb_script_class, .name = "Deep::Er::Probe",
                                                    .methods = good, .method_count = 1)),
        ==, TB_SCRIPT_OK);
    expect_ruby(script, "if Deep::Er::Probe.new.ping != nil\n"
                        "  raise(Badger::Error, \"a method that gives nothing returns nil\")\n"
                        "end\n");
    TB_TEST_EXPECT_UINT(
        tb_script_define_class(script, TB_TEMPORARY(tb_script_class, .name = "Deep::Er::Probe")),
        ==, TB_SCRIPT_DUPLICATE);
    TB_TEST_EXPECT(mentions(tb_script_last_error(script)->message, "defined already"));
    TB_TEST_EXPECT_UINT(tb_script_define_error(script, "Deep::Er::Probe"), ==, TB_SCRIPT_DUPLICATE);
    TB_TEST_EXPECT_UINT(
        tb_script_define_class(script, TB_TEMPORARY(tb_script_class, .name = "Deep::Er::Probe::")),
        ==, TB_SCRIPT_INVALID);
    TB_TEST_EXPECT_UINT(
        tb_script_define_class(script, TB_TEMPORARY(tb_script_class, .name = "Two Words")), ==,
        TB_SCRIPT_INVALID);
    TB_TEST_EXPECT_UINT(
        tb_script_define_class(script, TB_TEMPORARY(tb_script_class, .name = "Named",
                                                    .methods = bad_name, .method_count = 1)),
        ==, TB_SCRIPT_INVALID);
    TB_TEST_EXPECT(mentions(tb_script_last_error(script)->message, "no Ruby method's"));
    TB_TEST_EXPECT_UINT(
        tb_script_define_class(script, TB_TEMPORARY(tb_script_class, .name = "Named",
                                                    .methods = no_function, .method_count = 1)),
        ==, TB_SCRIPT_INVALID);
    TB_TEST_EXPECT_UINT(
        tb_script_define_class(script, TB_TEMPORARY(tb_script_class, .name = "Named",
                                                    .methods = too_many, .method_count = 1)),
        ==, TB_SCRIPT_INVALID);
    /* A constant on the path that is no module. */
    expect_ruby(script, "LIMIT = 3\n");
    TB_TEST_EXPECT_UINT(
        tb_script_define_class(script, TB_TEMPORARY(tb_script_class, .name = "LIMIT::Probe")), ==,
        TB_SCRIPT_INVALID);
    TB_TEST_EXPECT(mentions(tb_script_last_error(script)->message, "no module or class"));
    /* Refused, none of them was defined. */
    expect_ruby(script, "if Object.const_defined?(:Named)\n"
                        "  raise(Badger::Error, \"Named is defined\")\n"
                        "end\n");
    TB_TEST_EXPECT_STRING(tb_script_result_name(TB_SCRIPT_DUPLICATE), ==, "duplicate");
    TB_TEST_EXPECT_STRING(tb_script_result_name(TB_SCRIPT_IN_USE), ==, "in use");
    tb_script_destroy(script);
    close_case(&made);
}

/* A registry lists what it holds, and refuses a library without a name a
 * script may require, without a function, or of a name it holds. */
TB_TEST(script_native, a_registry_lists_its_libraries_and_refuses_bad_ones)
{
    native_case made = {0};
    open_case(&made);

    TB_TEST_EXPECT_UINT(tb_script_libraries_count(made.libraries), ==, 1);
    const tb_script_library *first = tb_script_libraries_at(made.libraries, 0);
    TB_TEST_REQUIRE_POINTER(first, !=, NULL);
    TB_TEST_EXPECT_STRING(first->name, ==, WEATHER);
    TB_TEST_EXPECT_POINTER(tb_script_libraries_at(made.libraries, 1), ==, NULL);
    TB_TEST_EXPECT_POINTER(tb_script_libraries_find(made.libraries, WEATHER), ==, first);
    TB_TEST_EXPECT_POINTER(tb_script_libraries_find(made.libraries, "elsewhere"), ==, NULL);
    TB_TEST_EXPECT_UINT(tb_script_libraries_users(made.libraries, "elsewhere"), ==, 0);
    TB_TEST_EXPECT_UINT(
        tb_script_libraries_add(made.libraries, TB_TEMPORARY(tb_script_library, .name = WEATHER,
                                                             .define = weather_define)),
        ==, TB_SCRIPT_DUPLICATE);
    TB_TEST_EXPECT_UINT(
        tb_script_libraries_add(made.libraries,
                                TB_TEMPORARY(tb_script_library, .define = weather_define)),
        ==, TB_SCRIPT_INVALID);
    TB_TEST_EXPECT_UINT(
        tb_script_libraries_add(made.libraries, TB_TEMPORARY(tb_script_library, .name = "other")),
        ==, TB_SCRIPT_INVALID);
    TB_TEST_EXPECT_UINT(
        tb_script_libraries_add(made.libraries, TB_TEMPORARY(tb_script_library, .name = "other.rb",
                                                             .define = weather_define)),
        ==, TB_SCRIPT_INVALID);
    TB_TEST_EXPECT_UINT(
        tb_script_libraries_add(made.libraries, TB_TEMPORARY(tb_script_library, .name = "../other",
                                                             .define = weather_define)),
        ==, TB_SCRIPT_INVALID);
    TB_TEST_EXPECT_UINT(tb_script_libraries_count(made.libraries), ==, 1);
    tb_script_libraries_destroy(NULL);
    close_case(&made);
}
