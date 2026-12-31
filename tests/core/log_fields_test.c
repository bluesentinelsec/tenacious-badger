#include "badger/arena.h"
#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/json.h"
#include "badger/log.h"
#include "badger/str.h"
#include "badger/test.h"
#include "badger/thread.h"
#include <string.h>

/* Fields on a record: given at a call and carried by loggers, what a
 * function handler sees of them, and what each formatter writes. Every case
 * ends with tb_log_shutdown(), so cases are independent. */

#define SEEN_FIELDS 160
#define SEEN_TEXT 128

/* A field as a handler was given it, copied: nothing of a record outlives
 * the call. */
typedef struct seen_field
{
    char key[TB_LOG_FIELD_KEY_MOST + 1];
    tb_log_field_type type;
    char text[SEEN_TEXT];
    size_t length;
    int64_t integer;
    uint64_t unsigned_integer;
    double number;
    bool boolean;
} seen_field;

/* The last record a function handler was given, and every line. */
typedef struct seen
{
    seen_field fields[SEEN_FIELDS];
    size_t field_count;
    bool fields_were_null;
    size_t records;
    char lines[16384];
    size_t length;
} seen;

static bool see_the_record(void *context, const tb_log_record *record, const char *text,
                           size_t length)
{
    seen *const state = (seen *)context;
    if (record->field_count > SEEN_FIELDS || length >= sizeof(state->lines) - state->length)
    {
        return false;
    }
    state->fields_were_null = record->fields == NULL;
    if (record->fields == NULL)
    {
        /* No fields, and then a count of none: anything else fails the record. */
        state->field_count = 0;
        if (record->field_count != 0)
        {
            return false;
        }
    }
    else
    {
        state->field_count = record->field_count;
    }
    for (size_t index = 0; index < state->field_count; index++)
    {
        const tb_log_field *const field = &record->fields[index];
        seen_field *const copy = &state->fields[index];
        *copy = TB_LITERAL(seen_field) TB_ZERO;
        (void)tb_fmt_buffer(copy->key, sizeof(copy->key), "%s", field->key);
        copy->type = field->type;
        switch (field->type)
        {
        case TB_LOG_FIELD_TEXT:
            copy->length = field->length;
            if (field->length > 0)
            {
                memcpy(copy->text, field->text,
                       field->length < SEEN_TEXT - 1 ? field->length : SEEN_TEXT - 1);
            }
            break;
        case TB_LOG_FIELD_INTEGER:
            copy->integer = field->integer;
            break;
        case TB_LOG_FIELD_UNSIGNED:
            copy->unsigned_integer = field->unsigned_integer;
            break;
        case TB_LOG_FIELD_NUMBER:
            copy->number = field->number;
            break;
        case TB_LOG_FIELD_BOOLEAN:
            copy->boolean = field->boolean;
            break;
        }
    }
    memcpy(state->lines + state->length, text, length);
    state->length += length;
    state->lines[state->length] = '\0';
    state->records++;
    return true;
}

/* A handler that sees, attached to `log`, which holds the only reference. */
static tb_log_handler *see_on(tb_log *log, seen *state)
{
    tb_log_handler *const handler = tb_log_handler_create(see_the_record, NULL, state);
    TB_TEST_REQUIRE_UINT(tb_log_add_handler(log, handler), ==, TB_LOG_OK);
    tb_log_handler_release(handler);
    return handler;
}

/* The root's console handler is replaced, so a case prints nothing. */
static tb_log *quiet_root(void)
{
    tb_log *const root = tb_log_get("");
    TB_TEST_REQUIRE_UINT(tb_log_clear_handlers(root), ==, TB_LOG_OK);
    return root;
}

static bool same_bits(double left, double right)
{
    return memcmp(&left, &right, sizeof(left)) == 0;
}

/* A double of given bits: an infinity or a NaN, which no constant spells
 * the same way for every compiler. */
static double of_bits(uint64_t bits)
{
    double value = {0};
    memcpy(&value, &bits, sizeof(value));
    return value;
}

#define POSITIVE_INFINITY_BITS UINT64_C(0x7ff0000000000000)
#define NEGATIVE_INFINITY_BITS UINT64_C(0xfff0000000000000)
#define QUIET_NAN_BITS UINT64_C(0x7ff8000000000000)

static void add_field(tb_log_field *fields, size_t *count, tb_log_field field)
{
    fields[*count] = field;
    (*count)++;
}

/* --- fields of a call ------------------------------------------------------------- */

/* The constructors fill the structure in, and nothing else does more. */
TB_TEST(core_log_fields, a_field_is_a_key_a_type_and_a_value)
{
    const tb_log_field text = tb_log_field_text("host", "example.org");
    const tb_log_field integer = tb_log_field_integer("delta", -3);
    const tb_log_field natural = tb_log_field_unsigned("bytes", UINT64_MAX);
    const tb_log_field number = tb_log_field_number("ratio", 0.5);
    const tb_log_field boolean = tb_log_field_boolean("cached", true);
    TB_TEST_EXPECT_STRING(text.key, ==, "host");
    TB_TEST_EXPECT_UINT(text.type, ==, TB_LOG_FIELD_TEXT);
    TB_TEST_EXPECT_STRING(text.text, ==, "example.org");
    TB_TEST_EXPECT_UINT(text.length, ==, 11);
    TB_TEST_EXPECT_UINT(integer.type, ==, TB_LOG_FIELD_INTEGER);
    TB_TEST_EXPECT_INT(integer.integer, ==, -3);
    TB_TEST_EXPECT_UINT(integer.length, ==, 0);
    TB_TEST_EXPECT_UINT(natural.type, ==, TB_LOG_FIELD_UNSIGNED);
    TB_TEST_EXPECT_UINT(natural.unsigned_integer, ==, UINT64_MAX);
    TB_TEST_EXPECT_UINT(number.type, ==, TB_LOG_FIELD_NUMBER);
    TB_TEST_EXPECT(same_bits(number.number, 0.5));
    TB_TEST_EXPECT_UINT(boolean.type, ==, TB_LOG_FIELD_BOOLEAN);
    TB_TEST_EXPECT(boolean.boolean);
}

/* A function handler is given the call's fields, in the order they were
 * given, through the function and through each macro. */
TB_TEST(core_log_fields, a_call_gives_its_fields_to_a_function_handler)
{
    tb_log *const root = quiet_root();
    tb_log *const log = tb_log_get("app.cook");
    seen state = TB_ZERO;
    const char bytes[] = {'a', '\0', 'b'};
    const tb_log_field fields[] = {
        tb_log_field_text("asset", "hero.png"),
        tb_log_field_integer("delta", -42),
        tb_log_field_unsigned("bytes", 88213),
        tb_log_field_number("seconds", 0.25),
        tb_log_field_boolean("cached", true),
        {.key = "raw", .type = TB_LOG_FIELD_TEXT, .text = bytes, .length = sizeof(bytes)}};
    (void)see_on(root, &state);
    TB_TEST_REQUIRE_UINT(tb_log_set_level(root, TB_LOG_TRACE), ==, TB_LOG_OK);

    TB_TEST_EXPECT_UINT(tb_log_info_fields(log, fields, TB_TEST_COUNT_OF(fields), "cooked %d", 1),
                        ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(state.field_count, ==, 6);
    TB_TEST_EXPECT_STRING(state.fields[0].key, ==, "asset");
    TB_TEST_EXPECT_UINT(state.fields[0].type, ==, TB_LOG_FIELD_TEXT);
    TB_TEST_EXPECT_STRING(state.fields[0].text, ==, "hero.png");
    TB_TEST_EXPECT_UINT(state.fields[0].length, ==, 8);
    TB_TEST_EXPECT_STRING(state.fields[1].key, ==, "delta");
    TB_TEST_EXPECT_INT(state.fields[1].integer, ==, -42);
    TB_TEST_EXPECT_STRING(state.fields[2].key, ==, "bytes");
    TB_TEST_EXPECT_UINT(state.fields[2].unsigned_integer, ==, 88213);
    TB_TEST_EXPECT_STRING(state.fields[3].key, ==, "seconds");
    TB_TEST_EXPECT(same_bits(state.fields[3].number, 0.25));
    TB_TEST_EXPECT_STRING(state.fields[4].key, ==, "cached");
    TB_TEST_EXPECT(state.fields[4].boolean);
    /* Text is bytes with a length: a NUL among them is kept. */
    TB_TEST_EXPECT_STRING(state.fields[5].key, ==, "raw");
    TB_TEST_EXPECT_UINT(state.fields[5].length, ==, 3);
    TB_TEST_EXPECT_BYTES(state.fields[5].text, bytes, sizeof(bytes));
    /* The default format writes no fields. */
    TB_TEST_EXPECT_STRING(state.lines, ==, "[INFO] [app.cook] cooked 1\n");

    /* Each level's macro takes them, and TB_LOG_FIELDS writes them in place. */
    TB_TEST_EXPECT_UINT(tb_log_debug_fields(log, fields, 1, "d"), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(state.field_count, ==, 1);
    TB_TEST_EXPECT_UINT(tb_log_warning_fields(log, fields, 2, "w"), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(state.field_count, ==, 2);
    TB_TEST_EXPECT_UINT(tb_log_error_fields(log, fields, 3, "e"), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(state.field_count, ==, 3);
    TB_TEST_EXPECT_UINT(tb_log_log_fields(log, TB_LOG_TRACE, fields, 4, "t"), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(state.field_count, ==, 4);
    TB_TEST_EXPECT_UINT(tb_log_info_fields(log,
                                           TB_LOG_FIELDS(tb_log_field_text("host", "example.org"),
                                                         tb_log_field_unsigned("port", 443)),
                                           "connected to %s", "it"),
                        ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(state.field_count, ==, 2);
    TB_TEST_EXPECT_STRING(state.fields[0].text, ==, "example.org");
    TB_TEST_EXPECT_UINT(state.fields[1].unsigned_integer, ==, 443);

    /* The primitive takes a message that is text already. */
    TB_TEST_EXPECT_UINT(tb_log_write(log, TB_LOG_INFO, "cook.c", 7, "done", 4, fields, 2), ==,
                        TB_LOG_OK);
    TB_TEST_EXPECT_UINT(state.field_count, ==, 2);
    TB_TEST_EXPECT_STRING(state.fields[1].key, ==, "delta");
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
}

/* A record with no fields has none: not an empty array, nothing. */
TB_TEST(core_log_fields, a_record_without_fields_has_none)
{
    tb_log *const root = quiet_root();
    seen state = TB_ZERO;
    (void)see_on(root, &state);
    TB_TEST_EXPECT_UINT(tb_log_info(root, "plain"), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(state.records, ==, 1);
    TB_TEST_EXPECT_UINT(state.field_count, ==, 0);
    TB_TEST_EXPECT(state.fields_were_null);
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
}

/* A key is a short ASCII word that is none of a record's own names; a field
 * that breaks the rule is refused, and its record is not written. */
TB_TEST(core_log_fields, fields_are_checked_before_a_record_is_written)
{
    static const char *const valid[] = {
        "a",
        "_private",
        "request.id",
        "content-length",
        "x9",
        "Time",
        "fields",
        "names",
        "a23456789012345678901234567890123456789012345678901234567890123"};
    static const char *const invalid[] = {
        "",          "9lives",
        ".dot",      "-dash",
        "two words", "a=b",
        "a\"b",      "caf\xc3\xa9",
        "time",      "level",
        "name",      "message",
        "file",      "line",
        "thread",    "a234567890123456789012345678901234567890123456789012345678901234"};
    tb_log *const root = quiet_root();
    seen state = TB_ZERO;
    tb_log_field many[TB_LOG_FIELD_MOST + 1] = TB_ZERO;
    (void)see_on(root, &state);
    TB_TEST_REQUIRE_UINT(tb_log_set_level(root, TB_LOG_INFO), ==, TB_LOG_OK);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(valid); index++)
    {
        const tb_log_field field = tb_log_field_boolean(valid[index], true);
        TB_TEST_CONTEXT("%s", valid[index]);
        TB_TEST_EXPECT_UINT(tb_log_fields_check(&field, 1), ==, TB_LOG_OK);
        TB_TEST_EXPECT_UINT(tb_log_info_fields(root, &field, 1, "ok"), ==, TB_LOG_OK);
    }
    TB_TEST_EXPECT_UINT(state.records, ==, TB_TEST_COUNT_OF(valid));
    for (size_t index = 0; index < TB_TEST_COUNT_OF(invalid); index++)
    {
        const tb_log_field field = tb_log_field_boolean(invalid[index], true);
        TB_TEST_CONTEXT("%s", invalid[index]);
        TB_TEST_EXPECT_UINT(tb_log_fields_check(&field, 1), ==, TB_LOG_INVALID);
        TB_TEST_EXPECT_UINT(tb_log_info_fields(root, &field, 1, "no"), ==, TB_LOG_INVALID);
        TB_TEST_EXPECT_UINT(tb_log_write(root, TB_LOG_INFO, NULL, 0, "no", 2, &field, 1), ==,
                            TB_LOG_INVALID);
        TB_TEST_EXPECT_UINT(tb_log_set_fields(root, &field, 1), ==, TB_LOG_INVALID);
    }
    {
        const tb_log_field no_key = tb_log_field_boolean(NULL, true);
        const tb_log_field no_type = {.key = "kind", .type = (tb_log_field_type)99};
        const tb_log_field no_text = {.key = "text", .type = TB_LOG_FIELD_TEXT, .length = 4};
        const tb_log_field empty_text = {.key = "text", .type = TB_LOG_FIELD_TEXT};
        TB_TEST_EXPECT_UINT(tb_log_info_fields(root, &no_key, 1, "no"), ==, TB_LOG_INVALID);
        TB_TEST_EXPECT_UINT(tb_log_info_fields(root, &no_type, 1, "no"), ==, TB_LOG_INVALID);
        TB_TEST_EXPECT_UINT(tb_log_info_fields(root, &no_text, 1, "no"), ==, TB_LOG_INVALID);
        TB_TEST_EXPECT_UINT(tb_log_fields_check(&empty_text, 1), ==, TB_LOG_OK);
    }
    /* One bad field among good ones refuses the record. */
    {
        const tb_log_field fields[] = {tb_log_field_boolean("good", true),
                                       tb_log_field_boolean("level", true)};
        TB_TEST_EXPECT_UINT(tb_log_info_fields(root, fields, 2, "no"), ==, TB_LOG_INVALID);
    }
    /* A call gives so many, and no more. */
    for (size_t index = 0; index < TB_TEST_COUNT_OF(many); index++)
    {
        many[index] = tb_log_field_unsigned("n", index);
    }
    TB_TEST_EXPECT_UINT(tb_log_fields_check(many, TB_LOG_FIELD_MOST), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_fields_check(many, TB_LOG_FIELD_MOST + 1), ==, TB_LOG_TOO_LARGE);
    TB_TEST_EXPECT_UINT(tb_log_info_fields(root, many, TB_LOG_FIELD_MOST + 1, "no"), ==,
                        TB_LOG_TOO_LARGE);
    TB_TEST_EXPECT_UINT(tb_log_set_fields(root, many, TB_LOG_FIELD_MOST + 1), ==, TB_LOG_TOO_LARGE);
    TB_TEST_EXPECT_UINT(tb_log_fields_check(NULL, 0), ==, TB_LOG_OK);
    /* Nothing that was refused was written, and no logger took a field. */
    TB_TEST_EXPECT_UINT(state.records, ==, TB_TEST_COUNT_OF(valid));
    TB_TEST_EXPECT_UINT(tb_log_field_count(root), ==, 0);
    /* A record below the threshold is filtered before its fields are looked at. */
    TB_TEST_EXPECT_UINT(tb_log_debug_fields(root, many, TB_LOG_FIELD_MOST + 1, "no"), ==,
                        TB_LOG_FILTERED);
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
}

/* --- fields a logger carries ----------------------------------------------------- */

/* A logger's fields are on every record it emits and every record its
 * descendants emit: the root's first, then each nearer logger's, then the
 * call's. They are copies. */
TB_TEST(core_log_fields, a_logger_carries_fields_to_its_records_and_its_descendants)
{
    tb_log *const root = quiet_root();
    tb_log *const app = tb_log_get("app");
    tb_log *const net = tb_log_get("app.net");
    tb_log *const other = tb_log_get("other");
    seen state = TB_ZERO;
    char service[16] = "assetd";
    char key[8] = "service";
    (void)see_on(root, &state);
    {
        const tb_log_field carried[] = {tb_log_field_text(key, service),
                                        tb_log_field_unsigned("pid", 4242)};
        TB_TEST_REQUIRE_UINT(tb_log_set_fields(root, carried, 2), ==, TB_LOG_OK);
    }
    /* What was given may go: the logger kept its own bytes. */
    memset(service, 'x', sizeof(service) - 1);
    memset(key, 'y', sizeof(key) - 1);
    TB_TEST_REQUIRE_UINT(
        tb_log_set_fields(app, TB_LOG_FIELDS(tb_log_field_text("component", "network"))), ==,
        TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_field_count(root), ==, 2);
    TB_TEST_EXPECT_UINT(tb_log_field_count(app), ==, 1);
    TB_TEST_EXPECT_UINT(tb_log_field_count(net), ==, 0);

    TB_TEST_EXPECT_UINT(
        tb_log_info_fields(net, TB_LOG_FIELDS(tb_log_field_integer("attempt", 3)), "retrying"), ==,
        TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(state.field_count, ==, 4);
    TB_TEST_EXPECT_STRING(state.fields[0].key, ==, "service");
    TB_TEST_EXPECT_STRING(state.fields[0].text, ==, "assetd");
    TB_TEST_EXPECT_STRING(state.fields[1].key, ==, "pid");
    TB_TEST_EXPECT_UINT(state.fields[1].unsigned_integer, ==, 4242);
    TB_TEST_EXPECT_STRING(state.fields[2].key, ==, "component");
    TB_TEST_EXPECT_STRING(state.fields[2].text, ==, "network");
    TB_TEST_EXPECT_STRING(state.fields[3].key, ==, "attempt");
    TB_TEST_EXPECT_INT(state.fields[3].integer, ==, 3);

    /* A message without fields of its own has the loggers'. */
    TB_TEST_EXPECT_UINT(tb_log_info(net, "plain"), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(state.field_count, ==, 3);
    /* A logger outside `app` has only the root's. */
    TB_TEST_EXPECT_UINT(tb_log_info(other, "elsewhere"), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(state.field_count, ==, 2);
    TB_TEST_EXPECT_STRING(state.fields[1].key, ==, "pid");

    /* Set again, they are replaced as a whole; set to none, they are gone. */
    TB_TEST_REQUIRE_UINT(tb_log_set_fields(app, TB_LOG_FIELDS(tb_log_field_boolean("debug", true))),
                         ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_info(net, "replaced"), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(state.field_count, ==, 3);
    TB_TEST_EXPECT_STRING(state.fields[2].key, ==, "debug");
    TB_TEST_REQUIRE_UINT(tb_log_set_fields(app, NULL, 0), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_set_fields(root, NULL, 0), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_field_count(root), ==, 0);
    TB_TEST_EXPECT_UINT(tb_log_info(net, "bare"), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(state.field_count, ==, 0);
    TB_TEST_EXPECT(state.fields_were_null);

    /* Text of no bytes, with no pointer at all, is carried as text of no bytes. */
    {
        const tb_log_field blank = {.key = "blank", .type = TB_LOG_FIELD_TEXT};
        TB_TEST_REQUIRE_UINT(tb_log_set_fields(root, &blank, 1), ==, TB_LOG_OK);
        TB_TEST_EXPECT_UINT(tb_log_info(net, "blank"), ==, TB_LOG_OK);
        TB_TEST_REQUIRE_UINT(state.field_count, ==, 1);
        TB_TEST_EXPECT_STRING(state.fields[0].key, ==, "blank");
        TB_TEST_EXPECT_UINT(state.fields[0].type, ==, TB_LOG_FIELD_TEXT);
        TB_TEST_EXPECT_UINT(state.fields[0].length, ==, 0);
    }

    /* Shutdown forgets them. */
    TB_TEST_REQUIRE_UINT(tb_log_set_fields(root, TB_LOG_FIELDS(tb_log_field_boolean("kept", true))),
                         ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_field_count(tb_log_get("")), ==, 0);
}

/* A key is on a record once: where it is given more than once, the last
 * given stays, so a call overrides its logger, and a logger its ancestors. */
TB_TEST(core_log_fields, a_key_given_again_replaces_the_earlier_one)
{
    tb_log *const root = quiet_root();
    tb_log *const app = tb_log_get("app");
    seen state = TB_ZERO;
    (void)see_on(root, &state);
    TB_TEST_REQUIRE_UINT(tb_log_set_fields(root, TB_LOG_FIELDS(tb_log_field_text("stage", "root"),
                                                               tb_log_field_integer("a", 1))),
                         ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_set_fields(app, TB_LOG_FIELDS(tb_log_field_text("stage", "app"),
                                                              tb_log_field_integer("b", 2))),
                         ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_info(app, "from the logger"), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(state.field_count, ==, 3);
    TB_TEST_EXPECT_STRING(state.fields[0].key, ==, "a");
    TB_TEST_EXPECT_STRING(state.fields[1].key, ==, "stage");
    TB_TEST_EXPECT_STRING(state.fields[1].text, ==, "app");
    TB_TEST_EXPECT_STRING(state.fields[2].key, ==, "b");

    TB_TEST_EXPECT_UINT(tb_log_info_fields(app,
                                           TB_LOG_FIELDS(tb_log_field_integer("b", 20),
                                                         tb_log_field_text("stage", "call"),
                                                         tb_log_field_integer("b", 200)),
                                           "from the call"),
                        ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(state.field_count, ==, 3);
    TB_TEST_EXPECT_STRING(state.fields[0].key, ==, "a");
    TB_TEST_EXPECT_STRING(state.fields[1].key, ==, "stage");
    TB_TEST_EXPECT_STRING(state.fields[1].text, ==, "call");
    TB_TEST_EXPECT_STRING(state.fields[2].key, ==, "b");
    TB_TEST_EXPECT_INT(state.fields[2].integer, ==, 200);

    /* A logger's own fields keep the last of a key too. */
    TB_TEST_REQUIRE_UINT(tb_log_set_fields(app, TB_LOG_FIELDS(tb_log_field_integer("n", 1),
                                                              tb_log_field_integer("n", 2))),
                         ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_field_count(app), ==, 1);
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
}

/* More fields than are gathered on the stack: every logger of a deep name
 * carrying as many as it may, and the call as many again. */
TB_TEST(core_log_fields, as_many_fields_as_the_loggers_and_the_call_may_give_are_gathered)
{
    static const char *const names[] = {"deep", "deep.er", "deep.er.still"};
    char keys[4][TB_LOG_FIELD_MOST][16] = TB_ZERO;
    tb_log_field fields[4][TB_LOG_FIELD_MOST] = TB_ZERO;
    tb_log *const root = quiet_root();
    seen state = TB_ZERO;
    (void)see_on(root, &state);
    for (size_t group = 0; group < 4; group++)
    {
        for (size_t index = 0; index < TB_LOG_FIELD_MOST; index++)
        {
            (void)tb_fmt_buffer(keys[group][index], sizeof(keys[group][index]), "k%zu_%zu", group,
                                index);
            fields[group][index] = tb_log_field_unsigned(keys[group][index], group * 100 + index);
        }
    }
    for (size_t group = 0; group < 3; group++)
    {
        TB_TEST_REQUIRE_UINT(
            tb_log_set_fields(tb_log_get(names[group]), fields[group], TB_LOG_FIELD_MOST), ==,
            TB_LOG_OK);
    }
    TB_TEST_EXPECT_UINT(
        tb_log_info_fields(tb_log_get(names[2]), fields[3], TB_LOG_FIELD_MOST, "all of them"), ==,
        TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(state.field_count, ==, 4 * TB_LOG_FIELD_MOST);
    for (size_t group = 0; group < 4; group++)
    {
        for (size_t index = 0; index < TB_LOG_FIELD_MOST; index++)
        {
            const seen_field *const field = &state.fields[group * TB_LOG_FIELD_MOST + index];
            TB_TEST_CONTEXT("field %zu of group %zu", index, group);
            TB_TEST_EXPECT_STRING(field->key, ==, keys[group][index]);
            TB_TEST_EXPECT_UINT(field->unsigned_integer, ==, group * 100 + index);
        }
    }
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
}

/* --- formatters ------------------------------------------------------------------ */

/* A record of a known time, with a field of each type. */
static const tb_log_field known_fields[] = {
    {.key = "asset", .type = TB_LOG_FIELD_TEXT, .text = "hero.png", .length = 8},
    {.key = "note", .type = TB_LOG_FIELD_TEXT, .text = "two words", .length = 9},
    {.key = "delta", .type = TB_LOG_FIELD_INTEGER, .integer = -42},
    {.key = "bytes", .type = TB_LOG_FIELD_UNSIGNED, .unsigned_integer = 88213},
    {.key = "seconds", .type = TB_LOG_FIELD_NUMBER, .number = 0.25},
    {.key = "cached", .type = TB_LOG_FIELD_BOOLEAN, .boolean = true},
    {.key = "empty", .type = TB_LOG_FIELD_TEXT, .text = "", .length = 0}};

static tb_log_record known_record(void)
{
    const tb_log_record record = {.level = TB_LOG_WARNING,
                                  .level_name = "WARNING",
                                  .name = "app.cook",
                                  .message = "slow \"cook\"",
                                  .length = 11,
                                  .file = "C:\\src\\game/cook\\cooker.c",
                                  .line = 42,
                                  .thread = 7,
                                  .seconds = 1796117405, /* 2026-12-01T09:30:05Z */
                                  .nanoseconds = 123456789,
                                  .fields = known_fields,
                                  .field_count = TB_TEST_COUNT_OF(known_fields)};
    return record;
}

/* `{fields}` writes each field as ` key=value`, and nothing for a record
 * with none; the default format has no such placeholder. */
TB_TEST(core_log_fields, the_text_format_writes_fields_where_it_is_asked_to)
{
    tb_log_record record = known_record();
    char text[512] = {0};
    (void)tb_log_format_record(TB_LOG_DEFAULT_FORMAT, &record, text, sizeof(text));
    TB_TEST_EXPECT_STRING(text, ==, "[WARNING] [app.cook] slow \"cook\"");
    (void)tb_log_format_record(TB_LOG_FIELDS_FORMAT, &record, text, sizeof(text));
    TB_TEST_EXPECT_STRING(text, ==,
                          "[WARNING] [app.cook] slow \"cook\" asset=hero.png note=\"two words\" "
                          "delta=-42 bytes=88213 seconds=0.25 cached=true empty=\"\"");
    (void)tb_log_format_record("{fields}|{message}", &record, text, sizeof(text));
    TB_TEST_EXPECT(tb_str_starts_with(text, " asset=hero.png"));
    record.fields = NULL;
    record.field_count = 0;
    (void)tb_log_format_record(TB_LOG_FIELDS_FORMAT, &record, text, sizeof(text));
    TB_TEST_EXPECT_STRING(text, ==, "[WARNING] [app.cook] slow \"cook\"");
}

/* The JSON of a known record, byte for byte: the record's own parts in
 * their order, then the fields. */
TB_TEST(core_log_fields, json_writes_a_record_as_one_object)
{
    static const char expected[] =
        "{\"time\":\"2026-12-01T09:30:05.123Z\",\"level\":\"WARNING\",\"name\":\"app.cook\","
        "\"file\":\"cooker.c\",\"line\":42,\"thread\":7,\"message\":\"slow \\\"cook\\\"\","
        "\"asset\":\"hero.png\",\"note\":\"two words\",\"delta\":-42,\"bytes\":88213,"
        "\"seconds\":0.25,\"cached\":true,\"empty\":\"\"}";
    tb_log_record record = known_record();
    char text[512] = {0};
    TB_TEST_EXPECT_UINT(tb_log_format_record_json(&record, text, sizeof(text)), ==,
                        sizeof(expected) - 1);
    TB_TEST_EXPECT_STRING(text, ==, expected);
    /* Truncated to the buffer, the whole length is still told. */
    TB_TEST_EXPECT_UINT(tb_log_format_record_json(&record, text, 8), ==, sizeof(expected) - 1);
    TB_TEST_EXPECT_STRING(text, ==, "{\"time\"");
    TB_TEST_EXPECT_UINT(tb_log_format_record_json(&record, NULL, 0), ==, sizeof(expected) - 1);
    /* Where the record was logged from is left out when it is not known. */
    record.file = "";
    record.line = 0;
    record.fields = NULL;
    record.field_count = 0;
    (void)tb_log_format_record_json(&record, text, sizeof(text));
    TB_TEST_EXPECT_STRING(text, ==,
                          "{\"time\":\"2026-12-01T09:30:05.123Z\",\"level\":\"WARNING\","
                          "\"name\":\"app.cook\",\"thread\":7,\"message\":\"slow \\\"cook\\\"\"}");
}

/* The same record as key=value pairs: text bare where it can be, quoted
 * where it cannot. */
TB_TEST(core_log_fields, logfmt_writes_a_record_as_pairs)
{
    static const char expected[] =
        "time=2026-12-01T09:30:05.123Z level=WARNING name=app.cook file=cooker.c line=42 "
        "thread=7 message=\"slow \\\"cook\\\"\" asset=hero.png note=\"two words\" delta=-42 "
        "bytes=88213 seconds=0.25 cached=true empty=\"\"";
    tb_log_record record = known_record();
    char text[512] = {0};
    TB_TEST_EXPECT_UINT(tb_log_format_record_logfmt(&record, text, sizeof(text)), ==,
                        sizeof(expected) - 1);
    TB_TEST_EXPECT_STRING(text, ==, expected);
    TB_TEST_EXPECT_UINT(tb_log_format_record_logfmt(&record, text, 6), ==, sizeof(expected) - 1);
    TB_TEST_EXPECT_STRING(text, ==, "time=");
    TB_TEST_EXPECT_UINT(tb_log_format_record_logfmt(&record, NULL, 0), ==, sizeof(expected) - 1);
    record.file = "";
    record.line = 0;
    record.level_name = "LEVEL 25";
    record.message = "plain";
    record.length = 5;
    record.fields = NULL;
    record.field_count = 0;
    (void)tb_log_format_record_logfmt(&record, text, sizeof(text));
    TB_TEST_EXPECT_STRING(text, ==,
                          "time=2026-12-01T09:30:05.123Z level=\"LEVEL 25\" name=app.cook "
                          "thread=7 message=plain");
}

/* What logfmt and `{fields}` write for each kind of text and number. */
TB_TEST(core_log_fields, logfmt_quotes_what_is_not_a_bare_word)
{
    const struct
    {
        tb_log_field field;
        const char *text;
    } cases[] = {
        {{.key = "v", .type = TB_LOG_FIELD_TEXT, .text = "bare", .length = 4}, " v=bare"},
        {{.key = "v", .type = TB_LOG_FIELD_TEXT, .text = "caf\xc3\xa9", .length = 5},
         " v=caf\xc3\xa9"},
        {{.key = "v", .type = TB_LOG_FIELD_TEXT, .text = "a b", .length = 3}, " v=\"a b\""},
        {{.key = "v", .type = TB_LOG_FIELD_TEXT, .text = "a=b", .length = 3}, " v=\"a=b\""},
        {{.key = "v", .type = TB_LOG_FIELD_TEXT, .text = "a\"b", .length = 3}, " v=\"a\\\"b\""},
        {{.key = "v", .type = TB_LOG_FIELD_TEXT, .text = "a\\b", .length = 3}, " v=\"a\\\\b\""},
        {{.key = "v", .type = TB_LOG_FIELD_TEXT, .text = "a\nb", .length = 3}, " v=\"a\\nb\""},
        {{.key = "v", .type = TB_LOG_FIELD_TEXT, .text = "a\x01", .length = 2}, " v=\"a\\u0001\""},
        {{.key = "v", .type = TB_LOG_FIELD_TEXT, .text = "a\x7f", .length = 2}, " v=\"a\\u007f\""},
        {{.key = "v", .type = TB_LOG_FIELD_TEXT, .text = "a\xff", .length = 2},
         " v=\"a\xef\xbf\xbd\""},
        {{.key = "v", .type = TB_LOG_FIELD_TEXT, .text = NULL, .length = 0}, " v=\"\""},
        {{.key = "v", .type = TB_LOG_FIELD_INTEGER, .integer = INT64_MIN},
         " v=-9223372036854775808"},
        {{.key = "v", .type = TB_LOG_FIELD_UNSIGNED, .unsigned_integer = UINT64_MAX},
         " v=18446744073709551615"},
        {{.key = "v", .type = TB_LOG_FIELD_NUMBER, .number = 1.0}, " v=1.0"},
        {{.key = "v", .type = TB_LOG_FIELD_NUMBER, .number = 1e300}, " v=1e+300"},
        {tb_log_field_number("v", of_bits(POSITIVE_INFINITY_BITS)), " v=inf"},
        {tb_log_field_number("v", of_bits(NEGATIVE_INFINITY_BITS)), " v=-inf"},
        {tb_log_field_number("v", of_bits(QUIET_NAN_BITS)), " v=nan"},
        {{.key = "v", .type = TB_LOG_FIELD_BOOLEAN, .boolean = false}, " v=false"},
        {{.key = "v", .type = (tb_log_field_type)99}, " v=\"\""}};
    for (size_t index = 0; index < TB_TEST_COUNT_OF(cases); index++)
    {
        const tb_log_record record = {.fields = &cases[index].field, .field_count = 1};
        char text[128] = {0};
        TB_TEST_CONTEXT("case %zu: %s", index, cases[index].text);
        (void)tb_log_format_record("{fields}", &record, text, sizeof(text));
        TB_TEST_EXPECT_STRING(text, ==, cases[index].text);
    }
}

/* A record of nothing at all, as a test or a tool might make one, is still
 * written: the formatters read no string that is not there. */
TB_TEST(core_log_fields, a_record_of_nothing_is_still_written)
{
    const tb_log_record record = {0};
    const tb_log_field odd = {.key = "odd", .type = (tb_log_field_type)99};
    const tb_log_record with_odd = {.fields = &odd, .field_count = 1};
    char text[256] = {0};
    (void)tb_log_format_record_json(&record, text, sizeof(text));
    TB_TEST_EXPECT_STRING(text, ==,
                          "{\"time\":\"1970-01-01T00:00:00.000Z\",\"level\":\"\",\"name\":\"\","
                          "\"thread\":0,\"message\":\"\"}");
    (void)tb_log_format_record_logfmt(&record, text, sizeof(text));
    TB_TEST_EXPECT_STRING(text, ==,
                          "time=1970-01-01T00:00:00.000Z level=\"\" name=\"\" thread=0 "
                          "message=\"\"");
    (void)tb_log_format_record_json(&with_odd, text, sizeof(text));
    TB_TEST_EXPECT(tb_str_ends_with(text, ",\"odd\":null}"));
}

/* The text of a string member, checked against bytes that may hold a NUL. */
static void expect_member_text(const tb_json_value *object, const char *key, const char *bytes,
                               size_t length)
{
    const tb_json_value *const value = tb_json_find(object, key, tb_str_length(key));
    const char *text = NULL;
    size_t text_length = {0};
    TB_TEST_CONTEXT("member %s", key);
    TB_TEST_REQUIRE_POINTER(value, !=, NULL);
    TB_TEST_REQUIRE_UINT(tb_json_type_of(value), ==, TB_JSON_STRING);
    text = tb_json_as_text(value, &text_length);
    TB_TEST_REQUIRE_UINT(text_length, ==, length);
    TB_TEST_EXPECT_BYTES(text, bytes, length);
}

#define EXPECT_MEMBER_TEXT(object, key, literal)                                                   \
    expect_member_text((object), (key), (literal), sizeof(literal) - 1)

/* Every line a JSON handler writes is one JSON object that a strict parser
 * reads, with every key once, and every value reads back as what was
 * logged: text with whatever it holds, integers to the last digit, and
 * numbers to the last bit. */
TB_TEST(core_log_fields, json_lines_read_back_as_the_values_that_were_logged)
{
    static const double numbers[] = {0.0,
                                     -0.0,
                                     0.1,
                                     1.0,
                                     -1.5,
                                     1e16,
                                     1e-7,
                                     1e300,
                                     5e-324,
                                     1.7976931348623157e308,
                                     3.141592653589793,
                                     123456789.125};
    static const char awkward[] = "quote \" backslash \\ slash / newline \n return \r tab \t "
                                  "backspace \b feed \f "
                                  "bell \x07 escape \x1b delete \x7f caf\xc3\xa9 \xe6\x97\xa5 "
                                  "\xf0\x9f\xa6\xa1 end";
    static const char with_nul[] = {'a', '\0', 'b'};
    static const char not_utf8[] = {'o', 'k', '\xff', '\xc3', '(', '\xe6', '\x97', '!'};
    tb_log *const root = quiet_root();
    tb_log *const log = tb_log_get("app.cook");
    seen state = TB_ZERO;
    tb_arena *const arena = tb_arena_create(TB_ARENA_DEFAULT_CHUNK_SIZE);
    tb_log_handler *const handler = see_on(root, &state);
    tb_log_field fields[8 + TB_TEST_COUNT_OF(numbers)] = TB_ZERO;
    char number_keys[TB_TEST_COUNT_OF(numbers)][8] = TB_ZERO;
    size_t count = {0};
    const tb_json_value *object = NULL;
    const tb_json_value *value = NULL;
    tb_json_error error = TB_ZERO;
    int64_t integer = {0};
    uint64_t natural = {0};
    double number = {0};
    bool boolean = false;
    const char *key = NULL;
    size_t key_length = {0};
    int line = {0};
    tb_log_result logged = TB_LOG_OK;

    TB_TEST_REQUIRE_UINT(tb_log_handler_set_formatter(handler, TB_LOG_FORMATTER_JSON), ==,
                         TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_set_fields(root, TB_LOG_FIELDS(tb_log_field_text("service", "t"))),
                         ==, TB_LOG_OK);
    add_field(fields, &count, tb_log_field_text("awkward", awkward));
    add_field(fields, &count,
              TB_LITERAL(tb_log_field){.key = "with_nul",
                                       .type = TB_LOG_FIELD_TEXT,
                                       .text = with_nul,
                                       .length = sizeof(with_nul)});
    add_field(fields, &count,
              TB_LITERAL(tb_log_field){.key = "not_utf8",
                                       .type = TB_LOG_FIELD_TEXT,
                                       .text = not_utf8,
                                       .length = sizeof(not_utf8)});
    add_field(fields, &count, tb_log_field_integer("least", INT64_MIN));
    add_field(fields, &count, tb_log_field_integer("most", INT64_MAX));
    add_field(fields, &count, tb_log_field_unsigned("greatest", UINT64_MAX));
    add_field(fields, &count, tb_log_field_boolean("yes", true));
    add_field(fields, &count, tb_log_field_boolean("no", false));
    for (size_t index = 0; index < TB_TEST_COUNT_OF(numbers); index++)
    {
        (void)tb_fmt_buffer(number_keys[index], sizeof(number_keys[index]), "n%zu", index);
        add_field(fields, &count, tb_log_field_number(number_keys[index], numbers[index]));
    }
    /* On one line, so that every compiler agrees which line it is. */
    line = __LINE__ + 1;
    logged = tb_log_warning_fields(log, fields, count, "a \"%s\"\tmessage", "quoted");
    TB_TEST_REQUIRE_UINT(logged, ==, TB_LOG_OK);

    /* One line, ended by the only newline in it. */
    TB_TEST_REQUIRE_UINT(state.length, >, 0);
    TB_TEST_EXPECT_UINT(tb_str_find_char(state.lines, 0, TB_STR_END, '\n'), ==, state.length - 1);
    TB_TEST_REQUIRE_UINT(tb_json_parse(state.lines, state.length - 1, NULL, arena, &object, &error),
                         ==, TB_JSON_OK);
    TB_TEST_REQUIRE_UINT(tb_json_type_of(object), ==, TB_JSON_OBJECT);

    /* The record's own parts come first, in their order, then the fields:
     * the root's, then the call's. */
    {
        static const char *const order[] = {"time",   "level",   "name",    "file",    "line",
                                            "thread", "message", "service", "awkward", "with_nul"};
        TB_TEST_EXPECT_UINT(tb_json_count(object), ==, 8 + count);
        for (size_t index = 0; index < TB_TEST_COUNT_OF(order); index++)
        {
            (void)tb_json_member_at(object, index, &key, &key_length);
            TB_TEST_EXPECT_STRING(key, ==, order[index]);
        }
    }
    {
        const char *time = NULL;
        size_t time_length = {0};
        value = tb_json_find(object, "time", 4);
        TB_TEST_REQUIRE_POINTER(value, !=, NULL);
        time = tb_json_as_text(value, &time_length);
        TB_TEST_REQUIRE_UINT(time_length, ==, 24);
        TB_TEST_EXPECT(time[4] == '-' && time[10] == 'T' && time[19] == '.' && time[23] == 'Z');
    }
    EXPECT_MEMBER_TEXT(object, "level", "WARNING");
    EXPECT_MEMBER_TEXT(object, "name", "app.cook");
    EXPECT_MEMBER_TEXT(object, "file", "log_fields_test.c");
    EXPECT_MEMBER_TEXT(object, "message", "a \"quoted\"\tmessage");
    EXPECT_MEMBER_TEXT(object, "service", "t");
    TB_TEST_REQUIRE(tb_json_as_int64(tb_json_find(object, "line", 4), &integer));
    TB_TEST_EXPECT_INT(integer, ==, line);
    TB_TEST_REQUIRE(tb_json_as_uint64(tb_json_find(object, "thread", 6), &natural));
    TB_TEST_EXPECT_UINT(natural, ==, tb_thread_current_id());

    /* Text comes back as it went in, but that bytes which are no UTF-8 are
     * U+FFFD, one for each. */
    EXPECT_MEMBER_TEXT(object, "awkward", awkward);
    expect_member_text(object, "with_nul", with_nul, sizeof(with_nul));
    EXPECT_MEMBER_TEXT(object, "not_utf8", "ok\xef\xbf\xbd\xef\xbf\xbd(\xef\xbf\xbd\xef\xbf\xbd!");

    TB_TEST_REQUIRE(tb_json_as_int64(tb_json_find(object, "least", 5), &integer));
    TB_TEST_EXPECT_INT(integer, ==, INT64_MIN);
    TB_TEST_REQUIRE(tb_json_as_int64(tb_json_find(object, "most", 4), &integer));
    TB_TEST_EXPECT_INT(integer, ==, INT64_MAX);
    TB_TEST_REQUIRE(tb_json_as_uint64(tb_json_find(object, "greatest", 8), &natural));
    TB_TEST_EXPECT_UINT(natural, ==, UINT64_MAX);
    TB_TEST_REQUIRE(tb_json_as_bool(tb_json_find(object, "yes", 3), &boolean));
    TB_TEST_EXPECT(boolean);
    TB_TEST_REQUIRE(tb_json_as_bool(tb_json_find(object, "no", 2), &boolean));
    TB_TEST_EXPECT(!boolean);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(numbers); index++)
    {
        TB_TEST_CONTEXT("number %zu", index);
        value = tb_json_find(object, number_keys[index], tb_str_length(number_keys[index]));
        TB_TEST_REQUIRE_POINTER(value, !=, NULL);
        TB_TEST_REQUIRE(tb_json_as_double(value, &number));
        TB_TEST_EXPECT(same_bits(number, numbers[index]));
    }

    /* JSON has no infinity and no NaN: they are null, and the line is still
     * JSON. */
    state.length = 0;
    count = 0;
    add_field(fields, &count, tb_log_field_number("up", of_bits(POSITIVE_INFINITY_BITS)));
    add_field(fields, &count, tb_log_field_number("down", of_bits(NEGATIVE_INFINITY_BITS)));
    add_field(fields, &count, tb_log_field_number("none", of_bits(QUIET_NAN_BITS)));
    TB_TEST_REQUIRE_UINT(tb_log_info_fields(log, fields, count, "not finite"), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_json_parse(state.lines, state.length - 1, NULL, arena, &object, &error),
                         ==, TB_JSON_OK);
    TB_TEST_EXPECT_UINT(tb_json_type_of(tb_json_find(object, "up", 2)), ==, TB_JSON_NULL);
    TB_TEST_EXPECT_UINT(tb_json_type_of(tb_json_find(object, "down", 4)), ==, TB_JSON_NULL);
    TB_TEST_EXPECT_UINT(tb_json_type_of(tb_json_find(object, "none", 4)), ==, TB_JSON_NULL);

    /* A level with no name, and a message from a script with no file. */
    state.length = 0;
    TB_TEST_REQUIRE_UINT(tb_log_write(log, 25, NULL, 0, "caf\xc3\xa9", 5, NULL, 0), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_json_parse(state.lines, state.length - 1, NULL, arena, &object, &error),
                         ==, TB_JSON_OK);
    EXPECT_MEMBER_TEXT(object, "level", "LEVEL 25");
    EXPECT_MEMBER_TEXT(object, "message", "caf\xc3\xa9");
    TB_TEST_EXPECT_POINTER(tb_json_find(object, "file", 4), ==, NULL);
    TB_TEST_EXPECT_POINTER(tb_json_find(object, "line", 4), ==, NULL);

    tb_arena_destroy(arena);
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
}

/* Each handler has a formatter of its own: one logger feeds text, JSON and
 * pairs at once, and a handler keeps its format while it writes another way. */
TB_TEST(core_log_fields, each_handler_formats_with_the_formatter_it_was_given)
{
    tb_log *const root = quiet_root();
    seen as_text = TB_ZERO;
    seen as_json = TB_ZERO;
    seen as_pairs = TB_ZERO;
    tb_log_handler *const text = see_on(root, &as_text);
    tb_log_handler *const json = see_on(root, &as_json);
    tb_log_handler *const pairs = see_on(root, &as_pairs);
    TB_TEST_EXPECT_UINT(tb_log_handler_formatter(text), ==, TB_LOG_FORMATTER_TEXT);
    TB_TEST_REQUIRE_UINT(tb_log_handler_set_format(text, "{message}{fields}"), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_handler_set_formatter(json, TB_LOG_FORMATTER_JSON), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_handler_set_formatter(pairs, TB_LOG_FORMATTER_LOGFMT), ==,
                         TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_handler_formatter(json), ==, TB_LOG_FORMATTER_JSON);
    TB_TEST_EXPECT_UINT(tb_log_handler_formatter(pairs), ==, TB_LOG_FORMATTER_LOGFMT);
    TB_TEST_EXPECT_UINT(tb_log_handler_set_formatter(json, TB_LOG_FORMATTER_FUNCTION), ==,
                        TB_LOG_INVALID);
    TB_TEST_EXPECT_UINT(tb_log_handler_set_formatter(json, (tb_log_formatter)99), ==,
                        TB_LOG_INVALID);
    TB_TEST_EXPECT_UINT(tb_log_handler_formatter(json), ==, TB_LOG_FORMATTER_JSON);

    TB_TEST_EXPECT_UINT(tb_log_write(root, TB_LOG_INFO, NULL, 0, "cooked", 6,
                                     TB_LOG_FIELDS(tb_log_field_text("asset", "hero.png"),
                                                   tb_log_field_unsigned("bytes", 12))),
                        ==, TB_LOG_OK);
    TB_TEST_EXPECT_STRING(as_text.lines, ==, "cooked asset=hero.png bytes=12\n");
    TB_TEST_EXPECT(tb_str_starts_with(as_json.lines, "{\"time\":\""));
    TB_TEST_EXPECT(tb_str_ends_with(
        as_json.lines, ",\"message\":\"cooked\",\"asset\":\"hero.png\",\"bytes\":12}\n"));
    TB_TEST_EXPECT(tb_str_starts_with(as_pairs.lines, "time="));
    TB_TEST_EXPECT(tb_str_ends_with(as_pairs.lines, " message=cooked asset=hero.png bytes=12\n"));

    /* Back to text, the handler has the format it had. */
    TB_TEST_REQUIRE_UINT(tb_log_handler_set_format(json, "{level}:{message}"), ==, TB_LOG_OK);
    as_json.length = 0;
    TB_TEST_EXPECT_UINT(tb_log_info(root, "still json"), ==, TB_LOG_OK);
    TB_TEST_EXPECT(tb_str_starts_with(as_json.lines, "{\"time\":\""));
    TB_TEST_REQUIRE_UINT(tb_log_handler_set_formatter(json, TB_LOG_FORMATTER_TEXT), ==, TB_LOG_OK);
    as_json.length = 0;
    TB_TEST_EXPECT_UINT(tb_log_info(root, "text again"), ==, TB_LOG_OK);
    TB_TEST_EXPECT_STRING(as_json.lines, ==, "INFO:text again\n");
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
}

/* A formatter of the program's own: it is given the record and a sink, which
 * badger/fmt.h writes to as well. */
static void format_as_csv(void *context, const tb_log_record *record, tb_log_sink *sink,
                          void *output)
{
    size_t *const calls = (size_t *)context;
    (*calls)++;
    sink(output, record->level_name, tb_str_length(record->level_name));
    (void)tb_fmt_write(sink, output, ",%s,%zu", record->name, record->field_count);
    for (size_t index = 0; index < record->field_count; index++)
    {
        (void)tb_fmt_write(sink, output, ",%s", record->fields[index].key);
    }
}

TB_TEST(core_log_fields, a_formatter_function_writes_the_line_its_handler_sends)
{
    tb_log *const root = quiet_root();
    seen state = TB_ZERO;
    size_t calls = {0};
    tb_log_handler *const handler = see_on(root, &state);
    TB_TEST_REQUIRE_UINT(tb_log_handler_set_formatter_function(handler, format_as_csv, &calls), ==,
                         TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_handler_formatter(handler), ==, TB_LOG_FORMATTER_FUNCTION);
    TB_TEST_EXPECT_UINT(tb_log_info_fields(tb_log_get("app"),
                                           TB_LOG_FIELDS(tb_log_field_boolean("a", true),
                                                         tb_log_field_boolean("b", true)),
                                           "ignored"),
                        ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_error(root, "ignored"), ==, TB_LOG_OK);
    /* The handler adds the newline, and nothing else. */
    TB_TEST_EXPECT_STRING(state.lines, ==, "INFO,app,2,a,b\nERROR,root,0\n");
    TB_TEST_EXPECT_UINT(calls, ==, 2);
    /* A built-in formatter replaces it. */
    TB_TEST_REQUIRE_UINT(tb_log_handler_set_formatter(handler, TB_LOG_FORMATTER_TEXT), ==,
                         TB_LOG_OK);
    state.length = 0;
    TB_TEST_EXPECT_UINT(tb_log_info(root, "plain"), ==, TB_LOG_OK);
    TB_TEST_EXPECT_STRING(state.lines, ==, "[INFO] [root] plain\n");
    TB_TEST_EXPECT_UINT(calls, ==, 2);
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
}

/* --- reentrancy ------------------------------------------------------------------ */

typedef struct reentry
{
    tb_log *log;
    tb_log_handler *handler;
    tb_log_result results[6];
    size_t field_count;
    tb_log_formatter formatter;
} reentry;

static void format_nothing(void *context, const tb_log_record *record, tb_log_sink *sink,
                           void *output)
{
    (void)context;
    (void)record;
    (void)sink;
    (void)output;
}

/* A handler that changes fields and formatters is refused; reads are answered. */
static bool reenter_from_a_handler(void *context, const tb_log_record *record, const char *text,
                                   size_t length)
{
    reentry *const state = (reentry *)context;
    const tb_log_field field = tb_log_field_boolean("nested", true);
    (void)record;
    (void)text;
    (void)length;
    state->results[0] = tb_log_set_fields(state->log, &field, 1);
    state->results[1] = tb_log_info_fields(state->log, &field, 1, "nested");
    state->results[2] = tb_log_write(state->log, TB_LOG_INFO, NULL, 0, "x", 1, &field, 1);
    state->results[3] = tb_log_handler_set_formatter(state->handler, TB_LOG_FORMATTER_JSON);
    state->results[4] = tb_log_handler_set_formatter_function(state->handler, format_nothing, NULL);
    state->results[5] = tb_log_handler_rotate(state->handler);
    state->field_count = tb_log_field_count(state->log);
    state->formatter = tb_log_handler_formatter(state->handler);
    return true;
}

TB_TEST(core_log_fields, a_handler_that_changes_fields_or_formatters_is_refused)
{
    reentry state = {0};
    state.log = tb_log_get("reentry");
    state.handler = tb_log_handler_create(reenter_from_a_handler, NULL, &state);
    TB_TEST_REQUIRE_UINT(tb_log_set_propagate(state.log, false), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_add_handler(state.log, state.handler), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(
        tb_log_set_fields(state.log, TB_LOG_FIELDS(tb_log_field_boolean("outer", true))), ==,
        TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_info(state.log, "outer"), ==, TB_LOG_OK);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(state.results); index++)
    {
        TB_TEST_CONTEXT("call %zu", index);
        TB_TEST_EXPECT_UINT(state.results[index], ==, TB_LOG_REENTRANT);
    }
    TB_TEST_EXPECT_UINT(state.field_count, ==, 1);
    TB_TEST_EXPECT_UINT(state.formatter, ==, TB_LOG_FORMATTER_TEXT);
    /* Nothing changed. */
    TB_TEST_EXPECT_UINT(tb_log_field_count(state.log), ==, 1);
    TB_TEST_EXPECT_UINT(tb_log_handler_formatter(state.handler), ==, TB_LOG_FORMATTER_TEXT);
    tb_log_handler_release(state.handler);
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
}

/* A formatter function runs inside the record too. */
static void log_from_a_formatter(void *context, const tb_log_record *record, tb_log_sink *sink,
                                 void *output)
{
    tb_log_result *const result = (tb_log_result *)context;
    *result = tb_log_info(tb_log_get(""), "inner");
    sink(output, record->message, record->length);
}

TB_TEST(core_log_fields, a_formatter_function_that_logs_is_refused)
{
    tb_log *const root = quiet_root();
    seen state = TB_ZERO;
    tb_log_result result = TB_LOG_OK;
    tb_log_handler *const handler = see_on(root, &state);
    TB_TEST_REQUIRE_UINT(
        tb_log_handler_set_formatter_function(handler, log_from_a_formatter, &result), ==,
        TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_info(root, "outer"), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(result, ==, TB_LOG_REENTRANT);
    TB_TEST_EXPECT_STRING(state.lines, ==, "outer\n");
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
}

/* --- threads --------------------------------------------------------------------- */

#define WRITERS 4
#define RECORDS_EACH 400

typedef struct writer
{
    tb_log *log;
    unsigned id;
    size_t failures;
} writer;

static void write_records_with_fields(void *context)
{
    writer *const state = (writer *)context;
    for (unsigned sequence = 0; sequence < RECORDS_EACH; sequence++)
    {
        const tb_log_field fields[] = {tb_log_field_unsigned("writer", state->id),
                                       tb_log_field_unsigned("sequence", sequence)};
        if (tb_log_info_fields(state->log, fields, 2, "step") != TB_LOG_OK)
        {
            state->failures++;
        }
    }
}

/* What the handler of the threads' case found wrong, and how far each
 * writer has got. */
typedef struct checked
{
    size_t records;
    size_t torn;
    unsigned next[WRITERS];
} checked;

/* The logger's fields are one of two sets, never some of each; and each
 * writer's records come in the order it wrote them. */
static bool check_the_fields(void *context, const tb_log_record *record, const char *text,
                             size_t length)
{
    checked *const state = (checked *)context;
    const tb_log_field *const fields = record->fields;
    bool whole = false;
    (void)text;
    (void)length;
    state->records++;
    if (record->field_count == 3)
    {
        whole = tb_str_equal(fields[0].key, "phase") && fields[0].length == 5 &&
                memcmp(fields[0].text, "first", 5) == 0;
    }
    else if (record->field_count == 5)
    {
        whole = tb_str_equal(fields[0].key, "phase") && fields[0].length == 6 &&
                memcmp(fields[0].text, "second", 6) == 0 && tb_str_equal(fields[1].key, "round") &&
                tb_str_equal(fields[2].key, "extra") && fields[2].boolean;
    }
    if (whole)
    {
        const tb_log_field *const writer_field = &fields[record->field_count - 2];
        const tb_log_field *const sequence = &fields[record->field_count - 1];
        whole = tb_str_equal(writer_field->key, "writer") &&
                writer_field->unsigned_integer < WRITERS && tb_str_equal(sequence->key, "sequence");
        if (whole)
        {
            whole = sequence->unsigned_integer == state->next[writer_field->unsigned_integer];
            state->next[writer_field->unsigned_integer]++;
        }
    }
    if (!whole)
    {
        state->torn++;
    }
    return true;
}

TB_TEST(core_log_fields, records_have_whole_fields_while_threads_log_and_another_sets_them)
{
    tb_log *const root = quiet_root();
    tb_log *const workers = tb_log_get("load.workers");
    checked state = {0};
    tb_thread threads[WRITERS] = TB_ZERO;
    writer writers[WRITERS] = TB_ZERO;
    tb_log_handler *const handler = tb_log_handler_create(check_the_fields, NULL, &state);
    TB_TEST_REQUIRE_UINT(tb_log_add_handler(root, handler), ==, TB_LOG_OK);
    tb_log_handler_release(handler);
    TB_TEST_REQUIRE_UINT(
        tb_log_set_fields(tb_log_get("load"), TB_LOG_FIELDS(tb_log_field_text("phase", "first"))),
        ==, TB_LOG_OK);
    for (unsigned index = 0; index < WRITERS; index++)
    {
        writers[index] = TB_LITERAL(writer){workers, index, 0};
        tb_thread_create(&threads[index], write_records_with_fields, &writers[index]);
    }
    for (unsigned change = 0; change < 300; change++)
    {
        /* The text is this loop's own, gone after the call: the logger copied it. */
        char phase[8] = {0};
        (void)tb_fmt_buffer(phase, sizeof(phase), "%s", change % 2 == 0 ? "second" : "first");
        if (change % 2 == 0)
        {
            TB_TEST_REQUIRE_UINT(
                tb_log_set_fields(tb_log_get("load"),
                                  TB_LOG_FIELDS(tb_log_field_text("phase", phase),
                                                tb_log_field_unsigned("round", change),
                                                tb_log_field_boolean("extra", true))),
                ==, TB_LOG_OK);
        }
        else
        {
            TB_TEST_REQUIRE_UINT(
                tb_log_set_fields(tb_log_get("load"),
                                  TB_LOG_FIELDS(tb_log_field_text("phase", phase))),
                ==, TB_LOG_OK);
        }
    }
    for (size_t index = 0; index < WRITERS; index++)
    {
        tb_thread_join(&threads[index]);
        TB_TEST_EXPECT_UINT(writers[index].failures, ==, 0);
        TB_TEST_EXPECT_UINT(state.next[index], ==, RECORDS_EACH);
    }
    TB_TEST_EXPECT_UINT(state.records, ==, WRITERS * RECORDS_EACH);
    TB_TEST_EXPECT_UINT(state.torn, ==, 0);
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
}

/* --- contracts ------------------------------------------------------------------- */

static void bad_fields_contract(void *context)
{
    const size_t *const choice = (const size_t *)context;
    tb_log *const root = tb_log_get("");
    const tb_log_record record = {.field_count = 1};
    char text[16] = {0};
    switch (*choice)
    {
    case 0:
        (void)tb_log_field_text("key", NULL);
        break;
    case 1:
        (void)tb_log_set_fields(NULL, NULL, 0);
        break;
    case 2:
        (void)tb_log_set_fields(root, NULL, 1);
        break;
    case 3:
        (void)tb_log_write(root, TB_LOG_INFO, NULL, 0, "x", 1, NULL, 1);
        break;
    case 4:
        (void)tb_log_info_fields(root, NULL, 1, "x");
        break;
    case 5:
        (void)tb_log_fields_check(NULL, 1);
        break;
    case 6:
        (void)tb_log_handler_set_formatter_function(NULL, format_nothing, NULL);
        break;
    case 7:
        (void)tb_log_format_record_json(NULL, text, sizeof(text));
        break;
    case 8:
        (void)tb_log_format_record_logfmt(&record, text, sizeof(text));
        break;
    case 9:
        (void)tb_log_format_record_json(&record, NULL, 4);
        break;
    case 10:
        (void)tb_log_field_count(NULL);
        break;
    case 11:
        (void)tb_log_handler_set_formatter(NULL, TB_LOG_FORMATTER_JSON);
        break;
    default:
        break;
    }
}

TB_TEST(core_log_fields, required_arguments_are_asserted)
{
    if (!tb_assert_library_enabled())
    {
        TB_TEST_SKIP("assertions disabled");
    }
    for (size_t choice = 0; choice < 12; choice++)
    {
        TB_TEST_CONTEXT("choice %zu", choice);
        TB_TEST_EXPECT_TRAP(bad_fields_contract, &choice, "assertion failed");
    }
}
