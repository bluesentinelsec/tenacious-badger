/* C structures by a table of their members: an element read and written
 * by its offset, and a whole structure set to its defaults, compared,
 * checked, saved to a file and loaded from one, to and from a JSON value,
 * and to and from a document of a registered, versioned format. One table
 * serves all of it; the GUI's inspector shows the same one. */
#include "badger/arena.h"
#include "badger/data.h"
#include "badger/fs.h"
#include "badger/json.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/test.h"
#include "data_fixture.h"

#include <math.h>
#include <string.h>

typedef struct item
{
    char name[12];
    int16_t count;
} item;

typedef struct hero
{
    char name[16];
    bool alive;
    int8_t lives;
    int32_t level;
    int64_t score;
    float health;
    double distance;
    int32_t job; /* an index of jobs */
    float at[3];
    float tint[4];
    int32_t keys[3];
    item held;
    item pack[2];
} hero;

static const char *const jobs[] = {"knight", "mage", "thief"};

static const tb_data_member item_members[] = {
    {.name = "name", .kind = TB_DATA_KIND_STRING, TB_DATA_MEMBER(item, name)},
    {.name = "count",
     .kind = TB_DATA_KIND_INT,
     .minimum = 0,
     .maximum = 99,
     .default_json = "1",
     TB_DATA_MEMBER(item, count)},
};

static const tb_data_member hero_members[] = {
    {.name = "name",
     .kind = TB_DATA_KIND_STRING,
     .doc = "What the hero is called.",
     .default_json = "\"Nameless\"",
     TB_DATA_MEMBER(hero, name)},
    {.name = "alive",
     .kind = TB_DATA_KIND_BOOL,
     .default_json = "true",
     TB_DATA_MEMBER(hero, alive)},
    {.name = "lives", .kind = TB_DATA_KIND_INT, .default_json = "3", TB_DATA_MEMBER(hero, lives)},
    {.name = "level",
     .kind = TB_DATA_KIND_INT,
     .minimum = 1,
     .maximum = 99,
     .default_json = "1",
     TB_DATA_MEMBER(hero, level)},
    {.name = "score", .kind = TB_DATA_KIND_INT, TB_DATA_MEMBER(hero, score)},
    {.name = "health",
     .kind = TB_DATA_KIND_FLOAT,
     .minimum = 0,
     .maximum = 1,
     .default_json = "0.8",
     TB_DATA_MEMBER(hero, health)},
    {.name = "distance",
     .kind = TB_DATA_KIND_FLOAT,
     .minimum = 0,
     .maximum = HUGE_VAL,
     TB_DATA_MEMBER(hero, distance)},
    {.name = "job",
     .kind = TB_DATA_KIND_ENUM,
     .choices = jobs,
     .choice_count = 3,
     .default_json = "\"mage\"",
     TB_DATA_MEMBER(hero, job)},
    {.name = "at", .kind = TB_DATA_KIND_VEC3, TB_DATA_MEMBER(hero, at)},
    {.name = "tint", .kind = TB_DATA_KIND_COLOR, TB_DATA_MEMBER(hero, tint)},
    {.name = "keys",
     .kind = TB_DATA_KIND_INT,
     .default_json = "[1, 2, 3]",
     TB_DATA_MEMBER_ARRAY(hero, keys)},
    {.name = "held",
     .kind = TB_DATA_KIND_STRUCT,
     TB_DATA_MEMBER(hero, held),
     .members = item_members,
     .member_count = 2,
     .type = "item"},
    {.name = "pack",
     .kind = TB_DATA_KIND_STRUCT,
     TB_DATA_MEMBER_ARRAY(hero, pack),
     .members = item_members,
     .member_count = 2,
     .type = "item"},
};

#define HERO_MEMBERS TB_TEST_COUNT_OF(hero_members)

static hero a_hero(void)
{
    return TB_LITERAL(hero){.name = "Brock",
                            .alive = true,
                            .lives = 2,
                            .level = 12,
                            .score = INT64_C(5000000000),
                            .health = 0.3f,
                            .distance = 1234.5,
                            .job = 2,
                            .at = {1.0f, 2.5f, -3.0f},
                            .tint = {1.0f, 0.5f, 0.25f, 1.0f},
                            .keys = {7, 8, 9},
                            .held = {.name = "sword", .count = 1},
                            .pack = {{.name = "apple", .count = 5}, {.name = "rope", .count = 2}}};
}

/* The text of a structure as tb_data_struct_save() writes it, for tb_free(). */
static char *saved_text(const hero *value)
{
    tb_stream sink = {0};
    size_t length = 0;

    tb_stream_open_buffer(NULL, &sink);
    TB_TEST_REQUIRE_UINT(tb_data_struct_save(hero_members, HERO_MEMBERS, value, &sink, NULL), ==,
                         TB_DATA_OK);
    const unsigned char *const bytes = tb_stream_buffer_bytes(&sink, &length);
    char *const text = (char *)tb_calloc(length + 1, 1);
    memcpy(text, bytes, length);
    (void)tb_stream_close(&sink);
    return text;
}

static tb_data_result load_text(hero *value, const char *text, tb_data_struct_error *error)
{
    return tb_data_struct_load(hero_members, HERO_MEMBERS, value, text, tb_str_length(text),
                               "hero.json", error);
}

/* ---------------------------------------------------------------------------
 * One element: the primitives.
 * ------------------------------------------------------------------------- */

/* A member is read and written where its row says it is, as the C type its
 * kind and its size say it is. */
TB_TEST(data_struct, a_member_is_read_and_written_by_its_offset_and_size)
{
    hero value = a_hero();
    tb_data_value held = TB_ZERO;

    TB_TEST_REQUIRE(tb_data_member_get(&hero_members[0], &value, 0, &held));
    TB_TEST_EXPECT_UINT(held.kind, ==, TB_DATA_KIND_STRING);
    TB_TEST_EXPECT_STRING(held.text, ==, "Brock");
    TB_TEST_REQUIRE(tb_data_member_get(&hero_members[2], &value, 0, &held));
    TB_TEST_EXPECT_INT(held.integer, ==, 2);
    TB_TEST_REQUIRE(tb_data_member_get(&hero_members[4], &value, 0, &held));
    TB_TEST_EXPECT_INT(held.integer, ==, INT64_C(5000000000));
    TB_TEST_REQUIRE(tb_data_member_get(&hero_members[5], &value, 0, &held));
    TB_TEST_EXPECT_FLOAT(held.number, ==, (double)0.3f);
    TB_TEST_REQUIRE(tb_data_member_get(&hero_members[6], &value, 0, &held));
    TB_TEST_EXPECT_FLOAT(held.number, ==, 1234.5);
    TB_TEST_REQUIRE(tb_data_member_get(&hero_members[7], &value, 0, &held));
    TB_TEST_EXPECT_INT(held.choice, ==, 2);
    TB_TEST_REQUIRE(tb_data_member_get(&hero_members[8], &value, 0, &held));
    TB_TEST_EXPECT_FLOAT(held.vector[1], ==, 2.5f);
    /* An array, an element at a time. */
    TB_TEST_REQUIRE(tb_data_member_get(&hero_members[10], &value, 2, &held));
    TB_TEST_EXPECT_INT(held.integer, ==, 9);
    TB_TEST_EXPECT(!tb_data_member_get(&hero_members[10], &value, 3, &held));
    /* A structure is no one value. */
    TB_TEST_EXPECT(!tb_data_member_get(&hero_members[11], &value, 0, &held));

    held = TB_LITERAL(tb_data_value){.kind = TB_DATA_KIND_INT, .integer = -128};
    TB_TEST_EXPECT(tb_data_member_set(&hero_members[2], &value, 0, &held));
    TB_TEST_EXPECT_INT(value.lives, ==, -128);
    /* More than its byte holds, a value of another kind, a text that does
     * not fit and a choice it has not are refused, and nothing is written. */
    held.integer = 200;
    TB_TEST_EXPECT(!tb_data_member_set(&hero_members[2], &value, 0, &held));
    TB_TEST_EXPECT(!tb_data_member_set(&hero_members[0], &value, 0, &held));
    held = TB_LITERAL(tb_data_value){.kind = TB_DATA_KIND_STRING, .text = "A name of sixteen"};
    TB_TEST_EXPECT(!tb_data_member_set(&hero_members[0], &value, 0, &held));
    held = TB_LITERAL(tb_data_value){.kind = TB_DATA_KIND_ENUM, .choice = 3};
    TB_TEST_EXPECT(!tb_data_member_set(&hero_members[7], &value, 0, &held));
    TB_TEST_EXPECT_INT(value.lives, ==, -128);
    TB_TEST_EXPECT_STRING(value.name, ==, "Brock");
    TB_TEST_EXPECT_INT(value.job, ==, 2);
}

/* A value is checked against its member's range and choices, with a reason
 * a person can read, and kept within the range as an editor keeps it. A
 * set looks at neither: the primitive decides nothing. */
TB_TEST(data_struct, a_value_is_checked_against_its_range_and_kept_within_it)
{
    const tb_data_member *const level = &hero_members[3];
    const tb_data_member *const distance = &hero_members[6];
    tb_data_value held = {.kind = TB_DATA_KIND_INT, .integer = 50};
    hero value = a_hero();

    TB_TEST_EXPECT_POINTER(tb_data_member_check(level, &held), ==, NULL);
    held.integer = 0;
    TB_TEST_EXPECT_STRING(tb_data_member_check(level, &held), ==, "below its minimum");
    held.integer = 100;
    TB_TEST_EXPECT_STRING(tb_data_member_check(level, &held), ==, "above its maximum");
    /* Set as it is given, out of range or not. */
    TB_TEST_EXPECT(tb_data_member_set(level, &value, 0, &held));
    TB_TEST_EXPECT_INT(value.level, ==, 100);
    tb_data_member_keep(level, &held);
    TB_TEST_EXPECT_INT(held.integer, ==, 99);
    /* One bound alone: the other is infinite. */
    held = TB_LITERAL(tb_data_value){.kind = TB_DATA_KIND_FLOAT, .number = 1e300};
    TB_TEST_EXPECT_POINTER(tb_data_member_check(distance, &held), ==, NULL);
    held.number = -1.0;
    TB_TEST_EXPECT_STRING(tb_data_member_check(distance, &held), ==, "below its minimum");
    tb_data_member_keep(distance, &held);
    TB_TEST_EXPECT_FLOAT(held.number, ==, 0.0);
    held.number = (double)NAN;
    TB_TEST_EXPECT_STRING(tb_data_member_check(distance, &held), ==, "not a number");
    held = TB_LITERAL(tb_data_value){.kind = TB_DATA_KIND_ENUM, .choice = 7};
    TB_TEST_EXPECT_STRING(tb_data_member_check(&hero_members[7], &held), ==,
                          "not one of its choices");
    TB_TEST_EXPECT_STRING(tb_data_member_check(level, &held), ==, "of another kind");
    /* With both bounds 0, any number. */
    held = TB_LITERAL(tb_data_value){.kind = TB_DATA_KIND_INT, .integer = -4000000};
    TB_TEST_EXPECT_POINTER(tb_data_member_check(&hero_members[4], &held), ==, NULL);
}

/* ---------------------------------------------------------------------------
 * A whole structure.
 * ------------------------------------------------------------------------- */

/* Every member's default is in the table, as JSON text, or is its kind's:
 * one call sets a structure, its arrays and the structures inside it. */
TB_TEST(data_struct, defaults_are_set_from_the_table)
{
    hero value = a_hero();

    TB_TEST_REQUIRE_UINT(tb_data_struct_defaults(hero_members, HERO_MEMBERS, &value, NULL), ==,
                         TB_DATA_OK);
    TB_TEST_EXPECT_STRING(value.name, ==, "Nameless");
    TB_TEST_EXPECT(value.alive);
    TB_TEST_EXPECT_INT(value.lives, ==, 3);
    TB_TEST_EXPECT_INT(value.level, ==, 1);
    TB_TEST_EXPECT_INT(value.score, ==, 0);
    TB_TEST_EXPECT_FLOAT(value.health, ==, 0.8f);
    TB_TEST_EXPECT_FLOAT(value.distance, ==, 0.0);
    TB_TEST_EXPECT_INT(value.job, ==, 1);
    TB_TEST_EXPECT_FLOAT(value.at[2], ==, 0.0f);
    /* A color's own default is opaque white. */
    TB_TEST_EXPECT_FLOAT(value.tint[0], ==, 1.0f);
    TB_TEST_EXPECT_FLOAT(value.tint[3], ==, 1.0f);
    TB_TEST_EXPECT_INT(value.keys[0], ==, 1);
    TB_TEST_EXPECT_INT(value.keys[2], ==, 3);
    TB_TEST_EXPECT_STRING(value.held.name, ==, "");
    TB_TEST_EXPECT_INT(value.held.count, ==, 1);
    TB_TEST_EXPECT_INT(value.pack[1].count, ==, 1);

    /* A default that is not of its member's kind names the member. */
    static const tb_data_member wrong[] = {
        {.name = "level",
         .kind = TB_DATA_KIND_INT,
         .default_json = "\"one\"",
         TB_DATA_MEMBER(hero, level)},
    };
    tb_data_struct_error error = TB_ZERO;
    TB_TEST_EXPECT_UINT(tb_data_struct_defaults(wrong, 1, &value, &error), ==, TB_DATA_INVALID);
    TB_TEST_EXPECT_STRING(error.member, ==, "level");
    TB_TEST_EXPECT_STRING(error.reason, ==, "not a whole number");
}

/* Two structures are compared member by member: text up to its NUL, and
 * nothing the table does not name, so padding and what follows a text's
 * NUL make no difference. */
TB_TEST(data_struct, two_structures_are_compared_by_their_members)
{
    hero left = a_hero();
    hero right = TB_ZERO;

    memset(&right, 0x5A, sizeof(right));
    right = a_hero();
    memcpy(right.name, "Brock\0junk", 10);
    TB_TEST_EXPECT(tb_data_struct_equal(hero_members, HERO_MEMBERS, &left, &right));
    right.pack[1].count = 3;
    TB_TEST_EXPECT(!tb_data_struct_equal(hero_members, HERO_MEMBERS, &left, &right));
    right = a_hero();
    right.at[2] = 0.5f;
    TB_TEST_EXPECT(!tb_data_struct_equal(hero_members, HERO_MEMBERS, &left, &right));
    right = a_hero();
    memcpy(right.name, "Brook", 6);
    TB_TEST_EXPECT(!tb_data_struct_equal(hero_members, HERO_MEMBERS, &left, &right));
    /* A part of the table compares that part. */
    TB_TEST_EXPECT(tb_data_struct_equal(hero_members + 1, 3, &left, &right));
}

/* A structure is checked against its table, and the first member at fault
 * is named by its path: an element of an array, a member of a structure. */
TB_TEST(data_struct, a_structure_is_checked_and_the_member_at_fault_is_named)
{
    hero value = a_hero();
    tb_data_struct_error error = TB_ZERO;

    TB_TEST_EXPECT_UINT(tb_data_struct_check(hero_members, HERO_MEMBERS, &value, &error), ==,
                        TB_DATA_OK);
    TB_TEST_EXPECT_STRING(error.member, ==, "");
    value.level = 120;
    TB_TEST_EXPECT_UINT(tb_data_struct_check(hero_members, HERO_MEMBERS, &value, &error), ==,
                        TB_DATA_INVALID);
    TB_TEST_EXPECT_STRING(error.member, ==, "level");
    TB_TEST_EXPECT_STRING(error.reason, ==, "above its maximum");
    TB_TEST_EXPECT_STRING(error.message, ==, "level: above its maximum");
    value = a_hero();
    value.pack[1].count = -1;
    TB_TEST_EXPECT_UINT(tb_data_struct_check(hero_members, HERO_MEMBERS, &value, &error), ==,
                        TB_DATA_INVALID);
    TB_TEST_EXPECT_STRING(error.member, ==, "pack[1].count");
    TB_TEST_EXPECT_STRING(error.reason, ==, "below its minimum");
    value = a_hero();
    memset(value.held.name, 'x', sizeof(value.held.name));
    TB_TEST_EXPECT_UINT(tb_data_struct_check(hero_members, HERO_MEMBERS, &value, &error), ==,
                        TB_DATA_INVALID);
    TB_TEST_EXPECT_STRING(error.member, ==, "held.name");
    TB_TEST_EXPECT_STRING(error.reason, ==, "text that is not ended");
    value = a_hero();
    value.job = 9;
    TB_TEST_EXPECT_UINT(tb_data_struct_check(hero_members, HERO_MEMBERS, &value, NULL), ==,
                        TB_DATA_INVALID);

    /* A row that describes no member is said, not guessed at. */
    static const tb_data_member rows[] = {
        {.name = "list", .kind = TB_DATA_KIND_LIST, TB_DATA_MEMBER(hero, level)},
    };
    TB_TEST_EXPECT_UINT(tb_data_struct_check(rows, 1, &value, &error), ==, TB_DATA_INVALID);
    TB_TEST_EXPECT_STRING(error.reason, ==, "a row that describes no member");
}

/* ---------------------------------------------------------------------------
 * Files and JSON.
 * ------------------------------------------------------------------------- */

/* A structure is written as JSON in its table's order: an enumeration by
 * its choice's name, a float in the fewest digits that read back the same,
 * an array as an array and a structure as an object. */
TB_TEST(data_struct, a_structure_is_written_as_json_a_person_can_read)
{
    static const char expected[] = "{\n"
                                   "  \"name\": \"Brock\",\n"
                                   "  \"alive\": true,\n"
                                   "  \"lives\": 2,\n"
                                   "  \"level\": 12,\n"
                                   "  \"score\": 5000000000,\n"
                                   "  \"health\": 0.3,\n"
                                   "  \"distance\": 1234.5,\n"
                                   "  \"job\": \"thief\",\n"
                                   "  \"at\": [\n"
                                   "    1.0,\n"
                                   "    2.5,\n"
                                   "    -3.0\n"
                                   "  ],\n"
                                   "  \"tint\": [\n"
                                   "    1.0,\n"
                                   "    0.5,\n"
                                   "    0.25,\n"
                                   "    1.0\n"
                                   "  ],\n"
                                   "  \"keys\": [\n"
                                   "    7,\n"
                                   "    8,\n"
                                   "    9\n"
                                   "  ],\n"
                                   "  \"held\": {\n"
                                   "    \"name\": \"sword\",\n"
                                   "    \"count\": 1\n"
                                   "  },\n"
                                   "  \"pack\": [\n"
                                   "    {\n"
                                   "      \"name\": \"apple\",\n"
                                   "      \"count\": 5\n"
                                   "    },\n"
                                   "    {\n"
                                   "      \"name\": \"rope\",\n"
                                   "      \"count\": 2\n"
                                   "    }\n"
                                   "  ]\n"
                                   "}\n";
    const hero value = a_hero();
    char *const text = saved_text(&value);

    TB_TEST_EXPECT_STRING(text, ==, expected);
    tb_free(text);
}

/* What was written reads back the same; a text names only what it changes;
 * and a text at fault is refused whole, with the member, the line and the
 * column, and the structure untouched. */
TB_TEST(data_struct, a_structure_is_read_back_and_a_fault_names_its_member_and_line)
{
    const hero value = a_hero();
    hero back = TB_ZERO;
    tb_data_struct_error error = TB_ZERO;
    char *const text = saved_text(&value);

    TB_TEST_REQUIRE_UINT(load_text(&back, text, &error), ==, TB_DATA_OK);
    TB_TEST_EXPECT(tb_data_struct_equal(hero_members, HERO_MEMBERS, &back, &value));
    TB_TEST_EXPECT_STRING(error.message, ==, "");
    tb_free(text);

    /* Only what it names, with a comment and a trailing comma. */
    TB_TEST_REQUIRE_UINT(
        load_text(&back, "{ // mine\n \"level\": 40, \"pack\": [{}, {\"count\": 9}], }", &error),
        ==, TB_DATA_OK);
    TB_TEST_EXPECT_INT(back.level, ==, 40);
    TB_TEST_EXPECT_INT(back.pack[1].count, ==, 9);
    TB_TEST_EXPECT_STRING(back.pack[1].name, ==, "rope");
    /* Fewer elements than an array has are its first. */
    TB_TEST_REQUIRE_UINT(load_text(&back, "{\"keys\": [70]}", &error), ==, TB_DATA_OK);
    TB_TEST_EXPECT_INT(back.keys[0], ==, 70);
    TB_TEST_EXPECT_INT(back.keys[1], ==, 8);
    TB_TEST_EXPECT_STRING(back.name, ==, "Brock");

    static const struct
    {
        const char *text;
        tb_data_result result;
        const char *member;
        const char *reason;
        size_t line;
        size_t column;
    } faults[] = {
        {"{\"level\": 41,\n \"lvl\": 2}", TB_DATA_INVALID, "lvl", "no member has this name", 2, 9},
        {"{\"level\": 2.5}", TB_DATA_INVALID, "level", "not a whole number", 1, 11},
        {"{\"level\": 100}", TB_DATA_INVALID, "level", "above its maximum", 1, 11},
        {"{\"lives\": 300}", TB_DATA_INVALID, "lives", "more than its member holds", 1, 11},
        {"{\"alive\": 1}", TB_DATA_INVALID, "alive", "neither true nor false", 1, 11},
        {"{\"health\": \"low\"}", TB_DATA_INVALID, "health", "not a number", 1, 12},
        {"{\"job\": \"bard\"}", TB_DATA_INVALID, "job", "not one of its choices", 1, 9},
        {"{\"job\": 1}", TB_DATA_INVALID, "job", "not one of its choices", 1, 9},
        {"{\"name\": \"A name of sixteen\"}", TB_DATA_INVALID, "name", "too long", 1, 10},
        {"{\"name\": 4}", TB_DATA_INVALID, "name", "not text", 1, 10},
        {"{\"at\": [1, 2]}", TB_DATA_INVALID, "at", "not an array of its numbers", 1, 8},
        {"{\"keys\": [1, 2, 3, 4]}", TB_DATA_INVALID, "keys", "more elements than its count", 1,
         10},
        {"{\"keys\": [1, \"two\", 3]}", TB_DATA_INVALID, "keys[1]", "not a whole number", 1, 14},
        {"{\"pack\": [{}, {\"count\": 100}]}", TB_DATA_INVALID, "pack[1].count",
         "above its maximum", 1, 25},
        {"{\"held\": 3}", TB_DATA_INVALID, "held", "not an object", 1, 10},
        {"[1, 2]", TB_DATA_INVALID, "", "not an object", 1, 1},
        {"{\"level\": }", TB_DATA_MALFORMED, "", NULL, 1, 0},
    };
    for (size_t index = 0; index < TB_TEST_COUNT_OF(faults); index++)
    {
        TB_TEST_CONTEXT("%s", faults[index].text);
        TB_TEST_EXPECT_UINT(load_text(&back, faults[index].text, &error), ==, faults[index].result);
        TB_TEST_EXPECT_UINT(error.result, ==, faults[index].result);
        TB_TEST_EXPECT_STRING(error.member, ==, faults[index].member);
        TB_TEST_EXPECT_UINT(error.line, ==, faults[index].line);
        if (faults[index].reason != NULL)
        {
            TB_TEST_EXPECT_STRING(error.reason, ==, faults[index].reason);
            TB_TEST_EXPECT_UINT(error.column, ==, faults[index].column);
        }
        TB_TEST_EXPECT(tb_str_starts_with(error.message, "hero.json:1:") ||
                       tb_str_starts_with(error.message, "hero.json:2:"));
        /* Refused whole: the level a fault's text also sets is not taken. */
        TB_TEST_EXPECT_INT(back.level, ==, 40);
    }
    TB_TEST_EXPECT_UINT(load_text(&back, "{\"level\": 100}", &error), ==, TB_DATA_INVALID);
    TB_TEST_EXPECT_STRING(error.message, ==, "hero.json:1:11: level: above its maximum");
}

/* What cannot be written as JSON is refused with its member: a number that
 * is not finite, a choice the member has not, a text that is not ended. */
TB_TEST(data_struct, a_structure_that_cannot_be_written_names_the_member)
{
    hero value = a_hero();
    tb_data_struct_error error = TB_ZERO;
    tb_stream sink = {0};

    tb_stream_open_buffer(NULL, &sink);
    value.at[1] = INFINITY;
    TB_TEST_EXPECT_UINT(tb_data_struct_save(hero_members, HERO_MEMBERS, &value, &sink, &error), ==,
                        TB_DATA_INVALID);
    TB_TEST_EXPECT_STRING(error.member, ==, "at");
    TB_TEST_EXPECT_STRING(error.reason, ==, "a number that is not finite");
    (void)tb_stream_close(&sink);
    tb_stream_open_buffer(NULL, &sink);
    value = a_hero();
    value.job = -1;
    TB_TEST_EXPECT_UINT(tb_data_struct_save(hero_members, HERO_MEMBERS, &value, &sink, &error), ==,
                        TB_DATA_INVALID);
    TB_TEST_EXPECT_STRING(error.member, ==, "job");
    (void)tb_stream_close(&sink);
    tb_stream_open_buffer(NULL, &sink);
    value = a_hero();
    memcpy(value.pack[0].name, "\xFF\xFE", 3);
    TB_TEST_EXPECT_UINT(tb_data_struct_save(hero_members, HERO_MEMBERS, &value, &sink, &error), ==,
                        TB_DATA_INVALID);
    TB_TEST_EXPECT_STRING(error.member, ==, "pack[0].name");
    TB_TEST_EXPECT_STRING(error.reason, ==, "text that is not UTF-8");
    (void)tb_stream_close(&sink);
}

/* The productivity target: a structure is saved to a file in one call and
 * loaded in one, with its defaults set by a third. A file that is not there
 * is told apart from one at fault, and a structure that cannot be written
 * leaves the file as it was. */
TB_TEST(data_struct, a_structure_is_saved_to_a_file_and_loaded_in_one_call_each)
{
    char directory[512] = {0};
    char path[600] = {0};
    size_t required = 0;
    hero value = a_hero();
    hero back = TB_ZERO;
    tb_data_struct_error error = TB_ZERO;

    TB_TEST_REQUIRE_UINT(
        tb_fs_temp_directory(TB_LITERAL(tb_path_view){0}, directory, sizeof(directory)), ==,
        TB_FS_OK);
    TB_TEST_REQUIRE_UINT(tb_path_join(tb_fs_native_style(),
                                      TB_LITERAL(tb_path_view){directory, tb_str_length(directory)},
                                      TB_LITERAL(tb_path_view){"hero.json", 9}, path, sizeof(path),
                                      &required),
                         ==, TB_PATH_OK);

    /* 1: the defaults. 2: the file, which is not there the first time. */
    TB_TEST_REQUIRE_UINT(tb_data_struct_defaults(hero_members, HERO_MEMBERS, &back, NULL), ==,
                         TB_DATA_OK);
    TB_TEST_EXPECT_UINT(tb_data_struct_load_file(path, hero_members, HERO_MEMBERS, &back, &error),
                        ==, TB_DATA_NOT_FOUND);
    TB_TEST_EXPECT_UINT(error.result, ==, TB_DATA_NOT_FOUND);
    TB_TEST_EXPECT_STRING(back.name, ==, "Nameless");
    /* 3: saved. */
    TB_TEST_REQUIRE_UINT(tb_data_struct_save_file(path, hero_members, HERO_MEMBERS, &value, &error),
                         ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(tb_data_struct_load_file(path, hero_members, HERO_MEMBERS, &back, &error),
                         ==, TB_DATA_OK);
    TB_TEST_EXPECT(tb_data_struct_equal(hero_members, HERO_MEMBERS, &back, &value));

    /* A structure that cannot be written leaves the file as it was. */
    value.health = NAN;
    TB_TEST_EXPECT_UINT(tb_data_struct_save_file(path, hero_members, HERO_MEMBERS, &value, &error),
                        ==, TB_DATA_INVALID);
    TB_TEST_EXPECT_STRING(error.member, ==, "health");
    back = TB_LITERAL(hero) TB_ZERO;
    TB_TEST_REQUIRE_UINT(tb_data_struct_load_file(path, hero_members, HERO_MEMBERS, &back, &error),
                         ==, TB_DATA_OK);
    TB_TEST_EXPECT_FLOAT(back.health, ==, 0.3f);
    /* A directory that is not there cannot be written to, and says so. */
    TB_TEST_EXPECT_UINT(tb_data_struct_save_file("no/such/place/hero.json", hero_members,
                                                 HERO_MEMBERS, &back, &error),
                        ==, TB_DATA_OUTPUT_FAILED);
    TB_TEST_EXPECT(tb_str_starts_with(error.message, "no/such/place/hero.json: "));
    TB_TEST_EXPECT_UINT(tb_fs_remove(TB_LITERAL(tb_path_view){path, tb_str_length(path)}), ==,
                        TB_FS_OK);
    TB_TEST_EXPECT_UINT(tb_fs_remove(TB_LITERAL(tb_path_view){directory, tb_str_length(directory)}),
                        ==, TB_FS_OK);
}

/* A structure is one value of a larger JSON document: written where a
 * value is due, and read from a parsed value. */
TB_TEST(data_struct, a_structure_is_a_value_of_a_larger_json_document)
{
    const hero value = a_hero();
    hero back = TB_ZERO;
    tb_stream sink = {0};
    size_t length = 0;
    const tb_json_value *root = NULL;
    tb_data_struct_error error = TB_ZERO;

    tb_stream_open_buffer(NULL, &sink);
    tb_json_writer *const writer = tb_json_writer_create(&sink, TB_JSON_COMPACT, NULL);
    TB_TEST_REQUIRE_UINT(tb_json_write_begin_object(writer), ==, TB_JSON_OK);
    TB_TEST_REQUIRE_UINT(tb_json_write_key(writer, "turn", 4), ==, TB_JSON_OK);
    TB_TEST_REQUIRE_UINT(tb_json_write_int64(writer, 3), ==, TB_JSON_OK);
    TB_TEST_REQUIRE_UINT(tb_json_write_key(writer, "hero", 4), ==, TB_JSON_OK);
    TB_TEST_REQUIRE_UINT(
        tb_data_struct_write_json(hero_members, HERO_MEMBERS, &value, writer, NULL), ==,
        TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(tb_json_write_end_object(writer), ==, TB_JSON_OK);
    TB_TEST_REQUIRE_UINT(tb_json_writer_finish(writer), ==, TB_JSON_OK);
    tb_json_writer_destroy(writer);

    const char *const text = (const char *)tb_stream_buffer_bytes(&sink, &length);
    tb_arena *const arena = tb_arena_create(TB_ARENA_DEFAULT_CHUNK_SIZE);
    TB_TEST_REQUIRE_UINT(tb_json_parse(text, length, NULL, arena, &root, NULL), ==, TB_JSON_OK);
    const tb_json_value *const held = tb_json_find(root, "hero", 4);
    TB_TEST_REQUIRE(held != NULL);
    TB_TEST_REQUIRE_UINT(tb_data_struct_read_json(hero_members, HERO_MEMBERS, &back, held, &error),
                         ==, TB_DATA_OK);
    TB_TEST_EXPECT(tb_data_struct_equal(hero_members, HERO_MEMBERS, &back, &value));
    /* The whole document is not a hero: its own keys are no member's. */
    TB_TEST_EXPECT_UINT(tb_data_struct_read_json(hero_members, HERO_MEMBERS, &back, root, &error),
                        ==, TB_DATA_INVALID);
    TB_TEST_EXPECT_STRING(error.member, ==, "turn");
    TB_TEST_EXPECT_UINT(error.line, ==, 0);
    tb_arena_destroy(arena);
    (void)tb_stream_close(&sink);
}

/* ---------------------------------------------------------------------------
 * The data model: one table, a registered type and a versioned document.
 * ------------------------------------------------------------------------- */

/* Version 1 of the format called the level a "rank". */
static void rename_rank(tb_data_check *check, tb_data_node *root, void *context)
{
    (void)check;
    (void)context;
    (void)tb_data_rename(root, "rank", "level");
}

/* The table registers as a type's fields, so a document of a versioned
 * format is filled from the structure and read back into it: the file is
 * checked and migrated by the data model, by the same description. */
TB_TEST(data_struct, the_table_is_a_registered_type_and_a_document_is_the_structure)
{
    tb_data_registry *const registry = tb_data_registry_create(NULL);
    tb_data_type *item_type = NULL;
    tb_data_type *hero_type = NULL;
    tb_data_document *document = NULL;
    tb_data_field_info field = {0};
    const hero value = a_hero();
    hero back = TB_ZERO;
    tb_data_struct_error error = TB_ZERO;

    TB_TEST_REQUIRE_UINT(
        tb_data_define_type(registry, TB_TEMPORARY(tb_data_type_info, .name = "item"), &item_type),
        ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(tb_data_add_members(item_type, item_members, 2), ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(
        tb_data_define_type(registry, TB_TEMPORARY(tb_data_type_info, .name = "hero"), &hero_type),
        ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(tb_data_add_members(hero_type, hero_members, HERO_MEMBERS), ==,
                         TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(
        tb_data_define_format(registry, TB_TEMPORARY(tb_data_format_info, .name = "test-hero",
                                                     .version = 2, .root_type = "hero")),
        ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(tb_data_add_migration(registry, "test-hero", 1, rename_rank, NULL), ==,
                         TB_DATA_OK);

    /* A field for each member, with its kind, its range and its default. */
    TB_TEST_EXPECT_UINT(tb_data_field_count(hero_type), ==, HERO_MEMBERS);
    tb_data_field_describe(hero_type, 3, &field);
    TB_TEST_EXPECT_STRING(field.name, ==, "level");
    TB_TEST_EXPECT_UINT(field.kind, ==, TB_DATA_KIND_INT);
    TB_TEST_EXPECT_UINT(field.flags, ==, TB_DATA_FIELD_MINIMUM | TB_DATA_FIELD_MAXIMUM);
    TB_TEST_EXPECT_FLOAT(field.maximum, ==, 99.0);
    TB_TEST_EXPECT_STRING(field.default_json, ==, "1");
    tb_data_field_describe(hero_type, 6, &field);
    TB_TEST_EXPECT_UINT(field.flags, ==, TB_DATA_FIELD_MINIMUM);
    tb_data_field_describe(hero_type, 10, &field);
    TB_TEST_EXPECT_UINT(field.kind, ==, TB_DATA_KIND_LIST);
    TB_TEST_EXPECT_UINT(field.element_kind, ==, TB_DATA_KIND_INT);
    tb_data_field_describe(hero_type, 12, &field);
    TB_TEST_EXPECT_UINT(field.element_kind, ==, TB_DATA_KIND_STRUCT);
    TB_TEST_EXPECT_STRING(field.type, ==, "item");

    /* The structure fills a document, which the data model writes. */
    TB_TEST_REQUIRE_UINT(tb_data_document_create(registry, "test-hero", &document), ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(
        tb_data_struct_to_node(hero_members, HERO_MEMBERS, &value, tb_data_root(document), &error),
        ==, TB_DATA_OK);
    TB_TEST_EXPECT_UINT(tb_data_check_document(document, NULL, NULL), ==, TB_DATA_OK);
    char *const text = data_save(document);
    TB_TEST_EXPECT(data_contains(text, "\"format\": \"test-hero\""));
    TB_TEST_EXPECT(data_contains(text, "\"health\": 0.3,"));
    TB_TEST_EXPECT(data_contains(text, "\"job\": \"thief\""));
    tb_data_document_destroy(document);

    /* And a document that was loaded fills the structure. */
    TB_TEST_REQUIRE_UINT(data_load(registry, text, TB_DATA_STAGE_RUN, &document, NULL), ==,
                         TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(
        tb_data_struct_from_node(hero_members, HERO_MEMBERS, &back, tb_data_root(document), &error),
        ==, TB_DATA_OK);
    TB_TEST_EXPECT(tb_data_struct_equal(hero_members, HERO_MEMBERS, &back, &value));
    tb_data_document_destroy(document);
    tb_free(text);

    /* An old file is migrated by the format, and what it leaves out is the
     * table's default, by the data model's own filling in. */
    back = TB_LITERAL(hero) TB_ZERO;
    TB_TEST_REQUIRE_UINT(data_load(registry,
                                   "{\"format\": \"test-hero\", \"version\": 1, \"rank\": 7}",
                                   TB_DATA_STAGE_RUN, &document, NULL),
                         ==, TB_DATA_OK);
    TB_TEST_REQUIRE_UINT(
        tb_data_struct_from_node(hero_members, HERO_MEMBERS, &back, tb_data_root(document), &error),
        ==, TB_DATA_OK);
    TB_TEST_EXPECT_INT(back.level, ==, 7);
    TB_TEST_EXPECT_STRING(back.name, ==, "Nameless");
    TB_TEST_EXPECT_FLOAT(back.health, ==, 0.8f);
    TB_TEST_EXPECT_INT(back.job, ==, 1);
    TB_TEST_EXPECT_INT(back.keys[1], ==, 2);
    /* A list the file leaves out is empty, and an array's elements keep
     * what they held. */
    TB_TEST_EXPECT_INT(back.pack[0].count, ==, 0);
    /* A value the structure cannot hold is refused, with its member. */
    tb_data_set_string(tb_data_get(tb_data_root(document), "name"),
                       "A name much longer than sixteen", 31);
    TB_TEST_EXPECT_UINT(
        tb_data_struct_from_node(hero_members, HERO_MEMBERS, &back, tb_data_root(document), &error),
        ==, TB_DATA_INVALID);
    TB_TEST_EXPECT_STRING(error.member, ==, "name");
    TB_TEST_EXPECT_STRING(error.reason, ==, "too long");
    TB_TEST_EXPECT_STRING(back.name, ==, "Nameless");
    tb_data_document_destroy(document);

    /* A structure member needs the name of its registered type. */
    static const tb_data_member untyped[] = {
        {.name = "held",
         .kind = TB_DATA_KIND_STRUCT,
         TB_DATA_MEMBER(hero, held),
         .members = item_members,
         .member_count = 2},
    };
    tb_data_type *other = NULL;
    TB_TEST_REQUIRE_UINT(
        tb_data_define_type(registry, TB_TEMPORARY(tb_data_type_info, .name = "other"), &other), ==,
        TB_DATA_OK);
    TB_TEST_EXPECT_UINT(tb_data_add_members(other, untyped, 1), ==, TB_DATA_INVALID);
    tb_data_registry_destroy(registry);
}
