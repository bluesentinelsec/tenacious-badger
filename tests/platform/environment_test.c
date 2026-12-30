/* The environment, on every platform: a variable set is the variable read,
 * as the same UTF-8, whether it fits the caller's buffer or not; one removed
 * is not set; and every variable is visited. Each case uses names of its
 * own, and removes them. */
#include "badger/environment.h"

#include "badger/test.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

/* What a variable holds, for a comparison; "(not set)" when it does not. */
static const char *value_of(const char *name, char *buffer, size_t capacity)
{
    size_t length = 0;
    const tb_environment_result result = tb_environment_get(name, buffer, capacity, &length);
    if (result == TB_ENVIRONMENT_NOT_SET)
    {
        return "(not set)";
    }
    if (result != TB_ENVIRONMENT_OK)
    {
        return "(failed)";
    }
    return buffer;
}

/* A variable holds what it was last set to, and a second value replaces
 * the first. */
TB_TEST(platform_environment, a_variable_set_is_the_variable_read)
{
    char buffer[64] = {0};
    size_t length = 0;

    TB_TEST_REQUIRE_UINT(tb_environment_set("TB_TEST_PLAIN", "first"), ==, TB_ENVIRONMENT_OK);
    TB_TEST_EXPECT_UINT(tb_environment_get("TB_TEST_PLAIN", buffer, sizeof(buffer), &length), ==,
                        TB_ENVIRONMENT_OK);
    TB_TEST_EXPECT_STRING(buffer, ==, "first");
    TB_TEST_EXPECT_UINT(length, ==, 5);
    TB_TEST_REQUIRE_UINT(tb_environment_set("TB_TEST_PLAIN", "the second"), ==, TB_ENVIRONMENT_OK);
    TB_TEST_EXPECT_STRING(value_of("TB_TEST_PLAIN", buffer, sizeof(buffer)), ==, "the second");
    TB_TEST_EXPECT_UINT(tb_environment_unset("TB_TEST_PLAIN"), ==, TB_ENVIRONMENT_OK);
}

/* A caller measures a value before it reads it: a buffer too small is told
 * how long the value is, and is left as it was. One byte more than the
 * value holds it. */
TB_TEST(platform_environment, a_buffer_too_small_is_told_the_length_and_left_alone)
{
    char buffer[16] = "untouched";
    size_t length = 99;

    TB_TEST_REQUIRE_UINT(tb_environment_set("TB_TEST_MEASURED", "0123456789"), ==,
                         TB_ENVIRONMENT_OK);
    TB_TEST_EXPECT_UINT(tb_environment_get("TB_TEST_MEASURED", NULL, 0, &length), ==,
                        TB_ENVIRONMENT_BUFFER_TOO_SMALL);
    TB_TEST_EXPECT_UINT(length, ==, 10);
    length = 99;
    TB_TEST_EXPECT_UINT(tb_environment_get("TB_TEST_MEASURED", buffer, 10, &length), ==,
                        TB_ENVIRONMENT_BUFFER_TOO_SMALL);
    TB_TEST_EXPECT_UINT(length, ==, 10);
    TB_TEST_EXPECT_STRING(buffer, ==, "untouched");
    TB_TEST_EXPECT_UINT(tb_environment_get("TB_TEST_MEASURED", buffer, 11, &length), ==,
                        TB_ENVIRONMENT_OK);
    TB_TEST_EXPECT_STRING(buffer, ==, "0123456789");
    TB_TEST_EXPECT_UINT(tb_environment_unset("TB_TEST_MEASURED"), ==, TB_ENVIRONMENT_OK);
}

/* A variable that was removed, or never set, is not set, which is not a
 * failure; removing one that is not set is not one either. */
TB_TEST(platform_environment, a_variable_removed_is_not_set)
{
    char buffer[16] = {0};
    size_t length = 99;

    TB_TEST_REQUIRE_UINT(tb_environment_set("TB_TEST_REMOVED", "here"), ==, TB_ENVIRONMENT_OK);
    TB_TEST_EXPECT_UINT(tb_environment_unset("TB_TEST_REMOVED"), ==, TB_ENVIRONMENT_OK);
    TB_TEST_EXPECT_UINT(tb_environment_get("TB_TEST_REMOVED", buffer, sizeof(buffer), &length), ==,
                        TB_ENVIRONMENT_NOT_SET);
    TB_TEST_EXPECT_UINT(length, ==, 0);
    TB_TEST_EXPECT_UINT(tb_environment_unset("TB_TEST_REMOVED"), ==, TB_ENVIRONMENT_OK);
    TB_TEST_EXPECT_UINT(tb_environment_unset("TB_TEST_NEVER_SET"), ==, TB_ENVIRONMENT_OK);
}

/* Set to nothing is not the same as not set: `FLAG=` in a shell is a
 * variable, and a program may tell the two apart. */
TB_TEST(platform_environment, a_variable_set_to_nothing_is_set)
{
    char buffer[8] = "x";
    size_t length = 99;

    TB_TEST_REQUIRE_UINT(tb_environment_set("TB_TEST_EMPTY", ""), ==, TB_ENVIRONMENT_OK);
    TB_TEST_EXPECT_UINT(tb_environment_get("TB_TEST_EMPTY", buffer, sizeof(buffer), &length), ==,
                        TB_ENVIRONMENT_OK);
    TB_TEST_EXPECT_STRING(buffer, ==, "");
    TB_TEST_EXPECT_UINT(length, ==, 0);
    /* With no room for the terminator, it is measured as any value is. */
    TB_TEST_EXPECT_UINT(tb_environment_get("TB_TEST_EMPTY", NULL, 0, &length), ==,
                        TB_ENVIRONMENT_BUFFER_TOO_SMALL);
    TB_TEST_EXPECT_UINT(tb_environment_unset("TB_TEST_EMPTY"), ==, TB_ENVIRONMENT_OK);
    TB_TEST_EXPECT_UINT(tb_environment_get("TB_TEST_EMPTY", buffer, sizeof(buffer), &length), ==,
                        TB_ENVIRONMENT_NOT_SET);
}

/* A name that could not be a variable's is refused by every function, and
 * changes nothing: an empty one, and one with '=', which would set another
 * variable. */
TB_TEST(platform_environment, a_name_that_cannot_be_one_is_refused)
{
    static const char *const names[] = {"", "TB_TEST=VALUE", "=TB_TEST"};
    char buffer[16] = {0};
    size_t length = 0;

    for (size_t index = 0; index < sizeof(names) / sizeof(names[0]); index++)
    {
        TB_TEST_CONTEXT("name '%s'", names[index]);
        TB_TEST_EXPECT_UINT(tb_environment_get(names[index], buffer, sizeof(buffer), &length), ==,
                            TB_ENVIRONMENT_INVALID);
        TB_TEST_EXPECT_UINT(tb_environment_set(names[index], "value"), ==, TB_ENVIRONMENT_INVALID);
        TB_TEST_EXPECT_UINT(tb_environment_unset(names[index]), ==, TB_ENVIRONMENT_INVALID);
    }
    TB_TEST_EXPECT_UINT(tb_environment_get("TB_TEST", buffer, sizeof(buffer), &length), ==,
                        TB_ENVIRONMENT_NOT_SET);
}

/* Text is UTF-8 on every platform: a name and a value outside ASCII, and
 * outside any one code page, come back byte for byte, with the length in
 * bytes. Windows keeps them as UTF-16 in between. */
TB_TEST(platform_environment, names_and_values_are_utf8)
{
    /* "TB_TEST_" then e-acute, t, e-acute; and a value in Latin, Greek,
     * Japanese and one character beyond U+FFFF. */
    static const char name[] = "TB_TEST_\xC3\x89T\xC3\x89";
    static const char value[] =
        "caf\xC3\xA9 \xCE\xB1\xCE\xB2 \xE6\x97\xA5\xE6\x9C\xAC \xF0\x9F\xA6\xA1";
    char buffer[64] = {0};
    size_t length = 0;

    TB_TEST_REQUIRE_UINT(tb_environment_set(name, value), ==, TB_ENVIRONMENT_OK);
    TB_TEST_EXPECT_UINT(tb_environment_get(name, buffer, sizeof(buffer), &length), ==,
                        TB_ENVIRONMENT_OK);
    TB_TEST_EXPECT_STRING(buffer, ==, value);
    TB_TEST_EXPECT_UINT(length, ==, sizeof(value) - 1);
    TB_TEST_EXPECT_UINT(tb_environment_unset(name), ==, TB_ENVIRONMENT_OK);
}

/* A value longer than any buffer a caller would guess comes back whole. */
TB_TEST(platform_environment, a_long_value_comes_back_whole)
{
    char value[4001] = {0};
    char buffer[4001] = {0};
    size_t length = 0;

    memset(value, 'v', sizeof(value) - 1);
    TB_TEST_REQUIRE_UINT(tb_environment_set("TB_TEST_LONG", value), ==, TB_ENVIRONMENT_OK);
    TB_TEST_EXPECT_UINT(tb_environment_get("TB_TEST_LONG", buffer, sizeof(buffer), &length), ==,
                        TB_ENVIRONMENT_OK);
    TB_TEST_EXPECT_UINT(length, ==, sizeof(value) - 1);
    TB_TEST_EXPECT(memcmp(buffer, value, sizeof(value)) == 0);
    TB_TEST_EXPECT_UINT(tb_environment_unset("TB_TEST_LONG"), ==, TB_ENVIRONMENT_OK);
}

typedef struct search
{
    const char *name;
    const char *value;
    size_t visited;
    size_t found;
    size_t stop_after; /* Visits after which the visitor stops; 0 for never. */
} search;

/* The adapter is tested without the engine's strings. */
static bool same_text(const char *left, const char *right)
{
    size_t index = 0;
    while (left[index] != '\0' && left[index] == right[index])
    {
        index++;
    }
    return left[index] == right[index];
}

static bool look_for(const char *name, const char *value, void *context)
{
    search *looking = (search *)context;
    looking->visited += 1;
    if (looking->name != NULL && same_text(name, looking->name) && same_text(value, looking->value))
    {
        looking->found += 1;
    }
    return looking->stop_after == 0 || looking->visited < looking->stop_after;
}

/* Every variable is visited once, with its name and its value apart, a
 * value with '=' in it included; and a visitor that has what it wants
 * stops the visit. */
TB_TEST(platform_environment, every_variable_is_visited_until_the_visitor_stops)
{
    search looking = {.name = "TB_TEST_VISITED", .value = "a=b=c"};
    search stopping = {.stop_after = 1};

    TB_TEST_REQUIRE_UINT(tb_environment_set("TB_TEST_VISITED", "a=b=c"), ==, TB_ENVIRONMENT_OK);
    TB_TEST_REQUIRE_UINT(tb_environment_set("TB_TEST_VISITED_TOO", "other"), ==, TB_ENVIRONMENT_OK);
    TB_TEST_EXPECT_UINT(tb_environment_visit(look_for, &looking), ==, TB_ENVIRONMENT_OK);
    TB_TEST_EXPECT_UINT(looking.found, ==, 1);
    TB_TEST_EXPECT_UINT(looking.visited, >=, 2);
    TB_TEST_EXPECT_UINT(tb_environment_visit(look_for, &stopping), ==, TB_ENVIRONMENT_OK);
    TB_TEST_EXPECT_UINT(stopping.visited, ==, 1);

    TB_TEST_EXPECT_UINT(tb_environment_unset("TB_TEST_VISITED"), ==, TB_ENVIRONMENT_OK);
    TB_TEST_EXPECT_UINT(tb_environment_unset("TB_TEST_VISITED_TOO"), ==, TB_ENVIRONMENT_OK);
    looking.found = 0;
    TB_TEST_EXPECT_UINT(tb_environment_visit(look_for, &looking), ==, TB_ENVIRONMENT_OK);
    TB_TEST_EXPECT_UINT(looking.found, ==, 0);
}
