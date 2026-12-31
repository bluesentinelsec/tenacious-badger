/* A program in C++ that uses the engine through its public headers: what its macros and
 * its functions make in C, they make here, and the two languages' names link. That every
 * header is read at all is the other source's, which the build writes. */
#include "starting_values.hpp"

#include "badger/allocator.h"
#include "badger/arena.h"
#include "badger/array.h"
#include "badger/assert.h"
#include "badger/environment.h"
#include "badger/fmt.h"
#include "badger/gui.h"
#include "badger/keymap.h"
#include "badger/language.h"
#include "badger/log.h"
#include "badger/math.h"
#include "badger/test.h"
#include "badger/text.h"

#include <string>
#include <type_traits>

TB_STATIC_ASSERT(TB_ALIGN_OF(double) == alignof(double), "an alignment is C++'s own");
TB_STATIC_ASSERT((std::is_same<decltype(TB_WIDGET_NONE), tb_widget>::value),
                 "a literal has its type");

TB_TEST(cpp, a_macro_that_makes_a_value_makes_one)
{
    const tb_vec2 sum = tb_vec2_add(TB_LITERAL(tb_vec2){1.0f, 2.0f}, tb_vec2{3.0f, 4.0f});
    const tb_text text = TB_TEXT("badger");
    const tb_keystroke key = TB_KEYSTROKE_KEY(TB_KEYSTROKE_CHARACTER, 0);
    const tb_gui_value value = tb_gui_int(7);

    TB_TEST_EXPECT(sum.x == 4.0f && sum.y == 6.0f);
    TB_TEST_EXPECT_UINT(text.length, ==, 6u);
    TB_TEST_EXPECT(key.key == TB_KEYSTROKE_CHARACTER);
    TB_TEST_EXPECT(value.type == TB_GUI_TYPE_INT && value.integer == 7);
    use_starting_values();
}

static double sum_of(const double *values, size_t count)
{
    double sum = 0.0;

    for (size_t index = 0; index < count; index++)
    {
        sum += values[index];
    }
    return sum;
}

/* An array made in place lives until the function given it returns, and is counted. */
TB_TEST(cpp, an_array_is_made_where_a_function_takes_it)
{
    const size_t count = sizeof(TB_TEMPORARY_ARRAY(double, 1.0, 2.5)) / sizeof(double);
    tb_log *const log = tb_log_get("cpp");

    TB_TEST_EXPECT(sum_of(TB_TEMPORARY_ARRAY(double, 1.0, 2.5), count) == 3.5);
    TB_TEST_EXPECT(tb_log_set_fields(log, TB_LOG_FIELDS(tb_log_field_text("host", "here"),
                                                        tb_log_field_integer("attempt", 3))) ==
                   TB_LOG_OK);
    TB_TEST_EXPECT(tb_log_set_fields(log, nullptr, 0) == TB_LOG_OK);
}

/* Each value is at the index it names, since the table has every index in order. */
TB_TEST(cpp, a_table_is_written_by_its_indices)
{
    static const char *const names[] = {TB_ENTRY(TB_LOG_OK, "ok"), TB_ENTRY(TB_LOG_OK + 1, "not")};

    TB_TEST_EXPECT_STRING(names[TB_LOG_OK], ==, "ok");
    TB_TEST_EXPECT_STRING(names[TB_LOG_OK + 1], ==, "not");
}

/* A structure of the program's own, in the engine's memory. */
struct particle
{
    double x;
    int age;
};

/* A string long enough that it has memory of its own, given back with it. */
static std::string named(const char *name)
{
    return std::string(64, '.') + name;
}

TB_TEST(cpp, a_string_that_lasts_as_long_as_its_check_is_checked)
{
    TB_TEST_EXPECT_STRING(named("badger").c_str(), ==, named("badger").c_str());
    TB_TEST_EXPECT_STRING(named("badger").c_str(), <, named("otter").c_str());
    TB_TEST_REQUIRE_STRING(named("badger").c_str(), !=, named("otter").c_str());
}

TB_TEST(cpp, memory_comes_as_the_type_it_is_asked_for)
{
    particle *const one = TB_ALLOCATOR_NEW(nullptr, particle);
    tb_arena *const arena = tb_arena_create(TB_ARENA_DEFAULT_CHUNK_SIZE);
    particle *const many = TB_ARENA_NEW_ARRAY(arena, particle, 8);
    tb_array *const array = TB_ARRAY_CREATE(nullptr, particle);
    const particle pushed = {1.5, 3};

    TB_ARRAY_PUSH(array, particle, pushed);
    TB_ASSERT_MSG(one->age == 0, "an assertion is an expression in C++ too");
    TB_TEST_EXPECT(one->age == 0 && many[7].age == 0);
    TB_TEST_EXPECT_INT(TB_ARRAY_AT(array, particle, 0)->age, ==, 3);
    tb_array_destroy(array);
    tb_arena_destroy(arena);
    TB_ALLOCATOR_DELETE(nullptr, particle, one);
}

/* The names of C and of C++ link both ways: a function called, and one given. */
static bool count_name(const char *name, const char *value, void *context)
{
    (void)value;
    *static_cast<size_t *>(context) += name != nullptr ? 1u : 0u;
    return true;
}

TB_TEST(cpp, functions_are_called_and_call_back)
{
    char text[32] = {};
    size_t names = 0;

    (void)tb_fmt_buffer(text, sizeof(text), "%d and %s", 3, "more");
    TB_TEST_EXPECT_STRING(text, ==, "3 and more");
    TB_TEST_EXPECT(tb_environment_visit(count_name, &names) == TB_ENVIRONMENT_OK);
    TB_TEST_EXPECT_UINT(names, >, 0u);
}
