/* What the clipboards of X11 and Wayland share, which needs no display: the
 * names text is asked for by and which of them is chosen, the conversion
 * of the Latin-1 one, the store of what a program offers, and the assembly
 * of content that comes in parts, as X11's INCR sends what is large. */
#include "platform/shared/clipboard_transfer.h"

#include "badger/memory.h"
#include "badger/str.h"

#include "badger/test.h"

#include <stdint.h>
#include <string.h>

/* Of what a holder offers, text is asked for by the name that says UTF-8,
 * then by the ones that do not; any other format by its own name alone. */
TB_TEST(platform_clipboard_transfer, the_best_name_offered_is_chosen)
{
    const char *const modern[] = {"TARGETS", "STRING", "text/plain", "UTF8_STRING", "image/png"};
    const char *const mime_only[] = {"text/html", TB_CLIPBOARD_TEXT, "text/plain"};
    const char *const old[] = {"TARGETS", "TIMESTAMP", NULL, "STRING"};
    const char *const image[] = {"TARGETS", "image/png"};

    TB_TEST_EXPECT_UINT(tb_clipboard_choose_target(TB_CLIPBOARD_TEXT, modern, 5), ==, 3);
    TB_TEST_EXPECT_UINT(tb_clipboard_choose_target(TB_CLIPBOARD_TEXT, mime_only, 3), ==, 1);
    TB_TEST_EXPECT_UINT(tb_clipboard_choose_target(TB_CLIPBOARD_TEXT, old, 4), ==, 3);
    TB_TEST_EXPECT_UINT(tb_clipboard_choose_target(TB_CLIPBOARD_TEXT, image, 2), ==, SIZE_MAX);
    TB_TEST_EXPECT_UINT(tb_clipboard_choose_target(TB_CLIPBOARD_TEXT, NULL, 0), ==, SIZE_MAX);
    TB_TEST_EXPECT_UINT(tb_clipboard_choose_target(TB_CLIPBOARD_PNG, modern, 5), ==, 4);
    TB_TEST_EXPECT_UINT(tb_clipboard_choose_target(TB_CLIPBOARD_PNG, mime_only, 3), ==, SIZE_MAX);
    TB_TEST_EXPECT_UINT(tb_clipboard_choose_target("text/html", mime_only, 3), ==, 0);

    TB_TEST_EXPECT_UINT(tb_clipboard_text_target_count(), ==, 5);
    TB_TEST_EXPECT_STRING(tb_clipboard_text_target(0), ==, "UTF8_STRING");
    for (size_t index = 0; index < tb_clipboard_text_target_count(); index++)
    {
        TB_TEST_EXPECT(tb_clipboard_target_is_text(tb_clipboard_text_target(index)));
    }
    TB_TEST_EXPECT(!tb_clipboard_target_is_text("text/html"));
    TB_TEST_EXPECT(tb_clipboard_target_is_latin1("STRING"));
    TB_TEST_EXPECT(!tb_clipboard_target_is_latin1("UTF8_STRING"));
}

/* ICCCM's STRING is Latin-1: it is read as UTF-8, and text is given in it
 * with '?' for what it lacks. */
TB_TEST(platform_clipboard_transfer, latin1_is_converted_both_ways)
{
    size_t length = 0;
    char *text = tb_clipboard_latin1_to_utf8("caf\xE9 \xA9", 6, &length);

    TB_TEST_EXPECT_UINT(length, ==, 8);
    TB_TEST_EXPECT_STRING(text, ==, "caf\xC3\xA9 \xC2\xA9");
    tb_free(text);

    text = tb_clipboard_utf8_to_latin1("caf\xC3\xA9 \xE2\x82\xAC \xF0\x9F\x98\x80!", 15, &length);
    TB_TEST_EXPECT_UINT(length, ==, 9);
    TB_TEST_EXPECT_STRING(text, ==, "caf\xE9 ? ?!");
    tb_free(text);

    text = tb_clipboard_latin1_to_utf8(NULL, 0, &length);
    TB_TEST_EXPECT_UINT(length, ==, 0);
    TB_TEST_EXPECT_STRING(text, ==, "");
    tb_free(text);
    /* A byte that begins no character is left out. */
    text = tb_clipboard_utf8_to_latin1("a\xFF"
                                       "b",
                                       3, &length);
    TB_TEST_EXPECT_STRING(text, ==, "ab");
    tb_free(text);
}

/* The store keeps copies of what a program offers, finds the text by any of
 * text's names, and answers each as the program asking expects it. */
TB_TEST(platform_clipboard_transfer, the_store_answers_for_what_it_holds)
{
    tb_clipboard_store store = {0};
    char text[] = "na\xC3\xAFve";
    const tb_clipboard_item items[] = {{TB_CLIPBOARD_TEXT, text, 6},
                                       {"application/x-test", "\x01\x00\x02", 3}};
    void *bytes = NULL;
    size_t length = 0;

    TB_TEST_EXPECT_UINT(tb_clipboard_store_query(&store, TB_CLIPBOARD_TEXT), ==,
                        TB_CLIPBOARD_EMPTY);
    TB_TEST_EXPECT_POINTER(tb_clipboard_store_find(&store, "UTF8_STRING"), ==, NULL);
    tb_clipboard_store_set(&store, items, 2);
    /* The store has copies: the caller's memory may go. */
    text[0] = 'X';
    TB_TEST_EXPECT_UINT(tb_clipboard_store_query(&store, TB_CLIPBOARD_TEXT), ==, TB_CLIPBOARD_OK);
    TB_TEST_EXPECT_UINT(tb_clipboard_store_query(&store, TB_CLIPBOARD_PNG), ==,
                        TB_CLIPBOARD_NO_FORMAT);
    for (size_t index = 0; index < tb_clipboard_text_target_count(); index++)
    {
        const tb_clipboard_stored *const found =
            tb_clipboard_store_find(&store, tb_clipboard_text_target(index));
        TB_TEST_CONTEXT("%s", tb_clipboard_text_target(index));
        TB_TEST_REQUIRE_POINTER(found, !=, NULL);
        TB_TEST_EXPECT_STRING(found->format, ==, TB_CLIPBOARD_TEXT);
    }
    TB_TEST_EXPECT_POINTER(tb_clipboard_store_find(&store, "text/html"), ==, NULL);

    TB_TEST_REQUIRE_UINT(tb_clipboard_store_read(&store, TB_CLIPBOARD_TEXT, &bytes, &length), ==,
                         TB_CLIPBOARD_OK);
    TB_TEST_EXPECT_STRING((const char *)bytes, ==, "na\xC3\xAFve");
    TB_TEST_EXPECT_UINT(length, ==, 6);
    tb_free(bytes);
    TB_TEST_EXPECT_UINT(tb_clipboard_store_read(&store, "text/html", &bytes, &length), ==,
                        TB_CLIPBOARD_NO_FORMAT);

    /* UTF-8 for the names that mean it, Latin-1 for the one that is. */
    bytes = tb_clipboard_store_serve(&store, "UTF8_STRING", &length);
    TB_TEST_EXPECT_UINT(length, ==, 6);
    TB_TEST_EXPECT_STRING((const char *)bytes, ==, "na\xC3\xAFve");
    tb_free(bytes);
    bytes = tb_clipboard_store_serve(&store, "STRING", &length);
    TB_TEST_EXPECT_UINT(length, ==, 5);
    TB_TEST_EXPECT_STRING((const char *)bytes, ==, "na\xEFve");
    tb_free(bytes);
    bytes = tb_clipboard_store_serve(&store, "application/x-test", &length);
    TB_TEST_EXPECT_UINT(length, ==, 3);
    TB_TEST_EXPECT_BYTES(bytes, "\x01\x00\x02", 3);
    tb_free(bytes);
    TB_TEST_EXPECT_POINTER(tb_clipboard_store_serve(&store, "image/png", &length), ==, NULL);
    TB_TEST_EXPECT_UINT(length, ==, 0);

    /* Setting it again replaces everything; nothing empties it. */
    tb_clipboard_store_set(&store, &items[1], 1);
    TB_TEST_EXPECT_UINT(tb_clipboard_store_query(&store, TB_CLIPBOARD_TEXT), ==,
                        TB_CLIPBOARD_NO_FORMAT);
    tb_clipboard_store_set(&store, NULL, 0);
    TB_TEST_EXPECT_UINT(tb_clipboard_store_query(&store, "application/x-test"), ==,
                        TB_CLIPBOARD_EMPTY);
    tb_clipboard_store_clear(&store);
}

/* Content that fits in one answer is all there at once. */
TB_TEST(platform_clipboard_transfer, a_whole_answer_is_the_content)
{
    tb_clipboard_incoming incoming = TB_ZERO;
    size_t length = 0;
    char *bytes = NULL;

    tb_clipboard_incoming_begin(&incoming, TB_CLIPBOARD_TRANSFER_LIMIT);
    TB_TEST_EXPECT(!tb_clipboard_incoming_finished(&incoming));
    TB_TEST_EXPECT_POINTER(tb_clipboard_incoming_take(&incoming, &length), ==, NULL);
    tb_clipboard_incoming_answer(&incoming, false, false, "whole", 5);
    TB_TEST_EXPECT(tb_clipboard_incoming_finished(&incoming));
    TB_TEST_EXPECT_UINT(incoming.state, ==, TB_CLIPBOARD_INCOMING_DONE);
    bytes = (char *)tb_clipboard_incoming_take(&incoming, &length);
    TB_TEST_EXPECT_UINT(length, ==, 5);
    TB_TEST_EXPECT_STRING(bytes, ==, "whole");
    tb_free(bytes);
    /* What was taken is gone. */
    TB_TEST_EXPECT_POINTER(tb_clipboard_incoming_take(&incoming, &length), ==, NULL);

    /* Content of no bytes is content. */
    tb_clipboard_incoming_begin(&incoming, TB_CLIPBOARD_TRANSFER_LIMIT);
    tb_clipboard_incoming_answer(&incoming, false, false, NULL, 0);
    bytes = (char *)tb_clipboard_incoming_take(&incoming, &length);
    TB_TEST_REQUIRE_POINTER(bytes, !=, NULL);
    TB_TEST_EXPECT_UINT(length, ==, 0);
    TB_TEST_EXPECT_STRING(bytes, ==, "");
    tb_free(bytes);

    /* A holder that has no such form refuses. */
    tb_clipboard_incoming_begin(&incoming, TB_CLIPBOARD_TRANSFER_LIMIT);
    tb_clipboard_incoming_answer(&incoming, true, false, NULL, 0);
    TB_TEST_EXPECT_UINT(incoming.state, ==, TB_CLIPBOARD_INCOMING_REFUSED);
    TB_TEST_EXPECT(tb_clipboard_incoming_finished(&incoming));
    TB_TEST_EXPECT_POINTER(tb_clipboard_incoming_take(&incoming, &length), ==, NULL);
    tb_clipboard_incoming_free(&incoming);
}

/* INCR: the holder says that parts follow, then sends them; a part of no
 * bytes is the end. The parts are joined in the order they came, however
 * many and however large. */
TB_TEST(platform_clipboard_transfer, parts_are_joined_until_an_empty_one)
{
    enum
    {
        PARTS = 37,
        PART_SIZE = 5000
    };
    tb_clipboard_incoming incoming = TB_ZERO;
    char *const part = (char *)tb_malloc(PART_SIZE);
    size_t length = 0;
    char *bytes = NULL;
    bool in_order = true;

    tb_clipboard_incoming_begin(&incoming, TB_CLIPBOARD_TRANSFER_LIMIT);
    /* A part before the holder answered is not this transfer's. */
    tb_clipboard_incoming_part(&incoming, "stray", 5);
    TB_TEST_EXPECT_UINT(incoming.state, ==, TB_CLIPBOARD_INCOMING_WAITING);
    tb_clipboard_incoming_answer(&incoming, false, true, NULL, 0);
    TB_TEST_EXPECT_UINT(incoming.state, ==, TB_CLIPBOARD_INCOMING_PARTS);
    /* A second answer is not expected, and changes nothing. */
    tb_clipboard_incoming_answer(&incoming, true, false, NULL, 0);
    TB_TEST_EXPECT_UINT(incoming.state, ==, TB_CLIPBOARD_INCOMING_PARTS);
    for (size_t index = 0; index < PARTS; index++)
    {
        memset(part, (int)('a' + index % 26u), PART_SIZE);
        /* The last part is short, as a last part is. */
        tb_clipboard_incoming_part(&incoming, part, index + 1 == PARTS ? 17u : PART_SIZE);
        TB_TEST_EXPECT(!tb_clipboard_incoming_finished(&incoming));
    }
    tb_clipboard_incoming_part(&incoming, NULL, 0);
    TB_TEST_EXPECT_UINT(incoming.state, ==, TB_CLIPBOARD_INCOMING_DONE);
    /* A part after the end is not this transfer's either. */
    tb_clipboard_incoming_part(&incoming, "late", 4);
    bytes = (char *)tb_clipboard_incoming_take(&incoming, &length);
    TB_TEST_REQUIRE_POINTER(bytes, !=, NULL);
    TB_TEST_REQUIRE_UINT(length, ==, (size_t)(PARTS - 1) * PART_SIZE + 17u);
    for (size_t index = 0; index < length; index++)
    {
        in_order = in_order && bytes[index] == (char)('a' + index / PART_SIZE % 26u);
    }
    TB_TEST_EXPECT(in_order);
    TB_TEST_EXPECT(bytes[length] == '\0');
    tb_free(bytes);
    tb_free(part);
}

/* More than the limit is refused as too large, and what came is let go. */
TB_TEST(platform_clipboard_transfer, content_over_the_limit_is_too_large)
{
    tb_clipboard_incoming incoming = TB_ZERO;
    size_t length = 0;

    tb_clipboard_incoming_begin(&incoming, 10);
    tb_clipboard_incoming_answer(&incoming, false, true, NULL, 0);
    tb_clipboard_incoming_part(&incoming, "123456", 6);
    TB_TEST_EXPECT_UINT(incoming.state, ==, TB_CLIPBOARD_INCOMING_PARTS);
    tb_clipboard_incoming_part(&incoming, "78901", 5);
    TB_TEST_EXPECT_UINT(incoming.state, ==, TB_CLIPBOARD_INCOMING_TOO_LARGE);
    TB_TEST_EXPECT(tb_clipboard_incoming_finished(&incoming));
    TB_TEST_EXPECT_POINTER(incoming.bytes, ==, NULL);
    tb_clipboard_incoming_part(&incoming, NULL, 0);
    TB_TEST_EXPECT_UINT(incoming.state, ==, TB_CLIPBOARD_INCOMING_TOO_LARGE);
    TB_TEST_EXPECT_POINTER(tb_clipboard_incoming_take(&incoming, &length), ==, NULL);

    /* A whole answer over the limit is too large as well. */
    tb_clipboard_incoming_begin(&incoming, 4);
    tb_clipboard_incoming_answer(&incoming, false, false, "12345", 5);
    TB_TEST_EXPECT_UINT(incoming.state, ==, TB_CLIPBOARD_INCOMING_TOO_LARGE);

    /* A stream is appended to until it ends: a pipe has no parts. */
    tb_clipboard_incoming_begin(&incoming, 16);
    tb_clipboard_incoming_append(&incoming, "pipe", 4);
    tb_clipboard_incoming_append(&incoming, "d", 1);
    tb_clipboard_incoming_end(&incoming);
    TB_TEST_EXPECT_UINT(incoming.state, ==, TB_CLIPBOARD_INCOMING_DONE);
    tb_clipboard_incoming_append(&incoming, "more", 4);
    {
        char *const bytes = (char *)tb_clipboard_incoming_take(&incoming, &length);
        TB_TEST_EXPECT_STRING(bytes, ==, "piped");
        tb_free(bytes);
    }
    tb_clipboard_incoming_free(&incoming);
}
