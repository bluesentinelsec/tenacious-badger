/* Scores read from files: parts, measures and what a score says of itself, in
 * both kinds of score, in every encoding and in an archive; what is wrong with
 * files and with parts; and memory that runs out at every allocation. */
#include "badger/arena.h"
#include "badger/fmt.h"
#include "badger/musicxml.h"
#include "badger/stream.h"
#include "badger/test.h"
#include "badger/zip.h"

#include "test_allocator.h"

#include <string.h>

#define TEXT_CAPACITY ((size_t)8192)
#define SONG_PARTS                                                                                 \
    "<part-list><score-part id=\"P1\"><part-name>Flute</part-name><part-abbreviation>Fl."          \
    "</part-abbreviation></score-part><score-part id=\"B\"><part-name> Bass </part-name>"          \
    "</score-part></part-list>"

/* A pickup and a measure, of two parts whose music is not in the order of the list. */
static const char partwise[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<score-partwise version=\"4.0\">\n"
    "<work><work-number>Op. 1</work-number><work-title>Songs</work-title></work>\n"
    "<movement-number>2</movement-number><movement-title>Caf\xC3\xA9</movement-title>\n"
    "<identification><creator type=\"poet\">L. One</creator><creator type=\"composer\">C. One"
    "</creator><creator type=\"composer\">C. Two</creator><creator type=\"arranger\">A. One"
    "</creator><creator>Nobody</creator><rights>CC0</rights><encoding><software>badger</software>"
    "<encoding-date>2027-01-01</encoding-date></encoding></identification>\n" SONG_PARTS
    "<part id=\"B\"><measure number=\"0\" implicit=\"yes\"/><measure number=\"1\" "
    "id=\"b1\"/></part>"
    "<part id=\"P1\"><measure number=\"0\" implicit=\"yes\"/><measure number=\"1\" id=\"a1\"/>"
    "</part></score-partwise>\n";

static const char timewise[] =
    "<score-timewise>" SONG_PARTS "<measure number=\"0\" implicit=\"yes\"><part id=\"P1\"/>"
    "<part id=\"B\"/></measure><measure number=\"X1\"><part id=\"B\"/><part id=\"P1\"/></measure>"
    "</score-timewise>";

static const char container[] =
    "<?xml version=\"1.0\"?><container><rootfiles><rootfile full-path=\"music/song.xml\" "
    "media-type=\"application/vnd.recordare.musicxml+xml\"/><rootfile full-path=\"song.pdf\" "
    "media-type=\"application/pdf\"/></rootfiles></container>";

static void expect_text(tb_text actual, const char *expected)
{
    TB_TEST_CONTEXT("is \"%.*s\", not \"%s\"", (int)actual.length,
                    actual.length > 0 ? actual.bytes : "", expected);
    TB_TEST_EXPECT(tb_text_equal(actual, tb_text_from_cstr(expected)));
}

static const tb_musicxml_score *read_song(const void *bytes, size_t length, tb_arena *arena)
{
    const tb_musicxml_score *score = NULL;
    tb_musicxml_error error = TB_ZERO;
    TB_TEST_CONTEXT("read");
    TB_TEST_REQUIRE_UINT(tb_musicxml_read(bytes, length, NULL, arena, &score, &error), ==,
                         TB_MUSICXML_OK);
    TB_TEST_EXPECT_STRING(error.reason, ==, "");
    return score;
}

/* Read what must fail, and check that it leaves nothing behind. */
static tb_musicxml_error fail_to_read(const void *bytes, size_t length,
                                      const tb_musicxml_options *options)
{
    static unsigned char room[1 << 20];
    tb_arena *const arena = tb_arena_create_fixed(room, sizeof(room));
    const tb_arena_mark before = tb_arena_get_mark(arena);
    tb_arena_mark after = TB_ZERO;
    const tb_musicxml_score *score = NULL;
    tb_musicxml_error error = TB_ZERO;
    const tb_musicxml_result result =
        tb_musicxml_read(bytes, length, options, arena, &score, &error);
    TB_TEST_EXPECT_UINT(result, !=, TB_MUSICXML_OK);
    TB_TEST_EXPECT_UINT(error.result, ==, result);
    TB_TEST_EXPECT(score == NULL);
    TB_TEST_EXPECT(error.reason != NULL && error.reason[0] != '\0');
    after = tb_arena_get_mark(arena);
    TB_TEST_EXPECT(memcmp(&before, &after, sizeof(before)) == 0);
    tb_arena_destroy(arena);
    return error;
}

/* An archive of the two files, either of which may be left out, as `.mxl` files are. */
static size_t pack(const char *directory, const char *name, const char *text, unsigned char *output,
                   size_t capacity)
{
    const char *const names[] = {"META-INF/container.xml", name};
    const char *const texts[] = {directory, text};
    tb_stream sink = TB_ZERO;
    tb_zip_writer *writer = NULL;
    const unsigned char *bytes = NULL;
    size_t length = 0;
    tb_stream_open_buffer(NULL, &sink);
    writer = tb_zip_writer_create(&sink, NULL);
    for (size_t index = 0; index < 2; index++)
    {
        tb_zip_entry entry = TB_ZERO;
        if (texts[index] == NULL)
        {
            continue;
        }
        entry.name = names[index];
        entry.name_length = tb_text_from_cstr(names[index]).length;
        entry.type = TB_ZIP_FILE;
        entry.method = TB_ZIP_DEFLATED;
        entry.size = tb_text_from_cstr(texts[index]).length;
        TB_TEST_REQUIRE_UINT(tb_zip_write_entry(writer, &entry, 6), ==, TB_ZIP_OK);
        TB_TEST_REQUIRE_UINT(tb_zip_write_data(writer, texts[index], (size_t)entry.size), ==,
                             TB_ZIP_OK);
    }
    TB_TEST_REQUIRE_UINT(tb_zip_writer_finish(writer), ==, TB_ZIP_OK);
    tb_zip_writer_destroy(writer);
    bytes = tb_stream_buffer_bytes(&sink, &length);
    TB_TEST_REQUIRE_UINT(length, <=, capacity);
    memcpy(output, bytes, length);
    (void)tb_stream_close(&sink);
    return length;
}

TB_TEST(musicxml_score, says_what_it_is)
{
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_info *info = NULL;
    info = tb_musicxml_info_of(read_song(partwise, sizeof(partwise) - 1, arena));
    expect_text(info->version, "4.0");
    TB_TEST_EXPECT(!info->is_timewise);
    expect_text(info->title, "Caf\xC3\xA9");
    expect_text(info->movement_title, "Caf\xC3\xA9");
    expect_text(info->movement_number, "2");
    expect_text(info->work_title, "Songs");
    expect_text(info->work_number, "Op. 1");
    expect_text(info->composer, "C. One");
    expect_text(info->lyricist, "L. One");
    expect_text(info->arranger, "A. One");
    expect_text(info->rights, "CC0");
    expect_text(info->software, "badger");
    expect_text(info->encoding_date, "2027-01-01");
    /* One that says nothing is of version 1.0, and has no name. */
    info = tb_musicxml_info_of(read_song(timewise, sizeof(timewise) - 1, arena));
    expect_text(info->version, "1.0");
    TB_TEST_EXPECT(info->is_timewise);
    expect_text(info->title, "");
    expect_text(info->composer, "");
    tb_arena_destroy(arena);
}

TB_TEST(musicxml_score, lists_its_parts_in_the_order_of_the_part_list)
{
    static const char *const texts[] = {partwise, timewise};
    tb_arena *const arena = tb_arena_create(0);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(texts); index++)
    {
        const tb_musicxml_score *const score =
            read_song(texts[index], tb_text_from_cstr(texts[index]).length, arena);
        tb_musicxml_part part = TB_ZERO;
        size_t found = 9;
        TB_TEST_CONTEXT("score %zu", index);
        TB_TEST_REQUIRE_UINT(tb_musicxml_part_count(score), ==, 2);
        tb_musicxml_part_at(score, 0, &part);
        expect_text(part.id, "P1");
        expect_text(part.name, "Flute");
        expect_text(part.abbreviation, "Fl.");
        TB_TEST_EXPECT_UINT(part.measure_count, ==, 2);
        expect_text(tb_xml_name(tb_musicxml_document(score), part.node), "score-part");
        tb_musicxml_part_at(score, 1, &part);
        expect_text(part.id, "B");
        expect_text(part.name, "Bass");
        expect_text(part.abbreviation, "");
        TB_TEST_EXPECT(tb_musicxml_find_part(score, TB_TEXT("B"), &found) && found == 1);
        TB_TEST_EXPECT(tb_musicxml_find_part(score, TB_TEXT("P1"), &found) && found == 0);
        found = 9;
        TB_TEST_EXPECT(!tb_musicxml_find_part(score, TB_TEXT("P2"), &found));
        TB_TEST_EXPECT(!tb_musicxml_find_part(score, TB_TEXT(""), &found));
        TB_TEST_EXPECT_UINT(found, ==, 9);
    }
    tb_arena_destroy(arena);
}

TB_TEST(musicxml_score, finds_each_measure_of_each_part)
{
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_score *score = read_song(partwise, sizeof(partwise) - 1, arena);
    tb_musicxml_measure measure = TB_ZERO;
    tb_text id = TB_ZERO;
    TB_TEST_REQUIRE_UINT(tb_musicxml_measure_count(score), ==, 2);
    tb_musicxml_measure_at(score, 0, 0, &measure);
    expect_text(measure.number, "0");
    TB_TEST_EXPECT(measure.is_implicit);
    /* The bass comes first in the file, and second in the list. */
    for (size_t part = 0; part < 2; part++)
    {
        tb_musicxml_measure_at(score, part, 1, &measure);
        expect_text(measure.number, "1");
        TB_TEST_EXPECT(!measure.is_implicit);
        TB_TEST_EXPECT(
            tb_xml_find_attribute(tb_musicxml_document(score), measure.node, TB_TEXT("id"), &id));
        expect_text(id, part == 0 ? "a1" : "b1");
    }
    score = read_song(timewise, sizeof(timewise) - 1, arena);
    TB_TEST_REQUIRE_UINT(tb_musicxml_measure_count(score), ==, 2);
    for (size_t part = 0; part < 2; part++)
    {
        tb_musicxml_measure_at(score, part, 0, &measure);
        expect_text(measure.number, "0");
        TB_TEST_EXPECT(measure.is_implicit);
        tb_musicxml_measure_at(score, part, 1, &measure);
        expect_text(measure.number, "X1");
        TB_TEST_EXPECT(!measure.is_implicit);
        expect_text(tb_xml_name(tb_musicxml_document(score), measure.node), "part");
        TB_TEST_EXPECT(
            tb_xml_find_attribute(tb_musicxml_document(score), measure.node, TB_TEXT("id"), &id));
        expect_text(id, part == 0 ? "P1" : "B");
    }
    tb_arena_destroy(arena);
}

/* A part may be listed and have no music. */
TB_TEST(musicxml_score, keeps_a_part_without_music)
{
    static const char text[] = "<score-partwise>" SONG_PARTS
                               "<part id=\"B\"><measure number=\"1\"/></part></score-partwise>";
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_score *const score = read_song(text, sizeof(text) - 1, arena);
    tb_musicxml_part part = TB_ZERO;
    tb_musicxml_part_at(score, 0, &part);
    TB_TEST_EXPECT_UINT(part.measure_count, ==, 0);
    tb_musicxml_part_at(score, 1, &part);
    TB_TEST_EXPECT_UINT(part.measure_count, ==, 1);
    TB_TEST_EXPECT_UINT(tb_musicxml_measure_count(score), ==, 1);
    tb_arena_destroy(arena);
}

TB_TEST(musicxml_score, refuses_parts_that_do_not_fit)
{
    typedef struct part_case
    {
        const char *music; /* After the part list. */
        bool is_timewise;
        tb_musicxml_result result;
        tb_musicxml_fault fault;
        const char *part;
    } part_case;
    static const part_case rows[] = {
        /* An ID of the score that is no part's. */
        {"<part id=\"P1\"><measure number=\"1\" id=\"m\"/></part><part id=\"m\"><measure "
         "number=\"1\"/></part>",
         false, TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_PART_REFERENCE, "m"},
        {"<part id=\"P1\"><measure number=\"1\"/></part><part id=\"P1\"><measure number=\"1\"/>"
         "</part>",
         false, TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_DUPLICATE_PART, "P1"},
        {"<part id=\"P1\"><measure number=\"1\"/><measure number=\"2\"/></part><part id=\"B\">"
         "<measure number=\"1\"/></part>",
         false, TB_MUSICXML_UNSUPPORTED, TB_MUSICXML_FAULT_PART_LENGTH, "B"},
        {"<measure number=\"1\" id=\"m\"><part id=\"m\"/></measure>", true, TB_MUSICXML_INVALID,
         TB_MUSICXML_FAULT_PART_REFERENCE, "m"},
        {"<measure number=\"1\"><part id=\"B\"/><part id=\"B\"/></measure>", true,
         TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_DUPLICATE_PART, "B"},
        {"<measure number=\"1\"><part id=\"P1\"/><part id=\"B\"/></measure><measure number=\"2\">"
         "<part id=\"P1\"/></measure>",
         true, TB_MUSICXML_UNSUPPORTED, TB_MUSICXML_FAULT_PART_LENGTH, ""},
        {"<measure number=\"1\"><part id=\"P1\"/></measure><measure number=\"2\">"
         "<part id=\"P1\"/><part id=\"B\"/></measure>",
         true, TB_MUSICXML_UNSUPPORTED, TB_MUSICXML_FAULT_PART_LENGTH, "B"},
    };
    for (size_t index = 0; index < TB_TEST_COUNT_OF(rows); index++)
    {
        const char *const name = rows[index].is_timewise ? "timewise" : "partwise";
        char text[TEXT_CAPACITY] = {0};
        const size_t length = tb_fmt_buffer(text, sizeof(text), "<score-%s>%s%s</score-%s>", name,
                                            SONG_PARTS, rows[index].music, name);
        tb_musicxml_error error = TB_ZERO;
        TB_TEST_CONTEXT("%s", rows[index].music);
        error = fail_to_read(text, length, NULL);
        TB_TEST_EXPECT_UINT(error.result, ==, rows[index].result);
        TB_TEST_EXPECT_STRING(tb_musicxml_fault_name(error.fault), ==,
                              tb_musicxml_fault_name(rows[index].fault));
        TB_TEST_EXPECT_STRING(error.part, ==, rows[index].part);
        TB_TEST_EXPECT_UINT(error.line, ==, 1);
        TB_TEST_EXPECT_UINT(error.column, >, 1);
    }
}

TB_TEST(musicxml_score, reads_utf_16)
{
    unsigned char wide[sizeof(timewise) * 2 + 2] = {0xFF, 0xFE};
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_score *score = NULL;
    for (size_t index = 0; index < sizeof(timewise) - 1; index++)
    {
        wide[2 + index * 2] = (unsigned char)timewise[index];
    }
    score = read_song(wide, sizeof(timewise) * 2, arena);
    TB_TEST_EXPECT_UINT(tb_musicxml_part_count(score), ==, 2);
    tb_arena_destroy(arena);
}

/* What is wrong with the file itself has a code of its own. */
TB_TEST(musicxml_score, tells_what_is_wrong_with_a_file)
{
    static const unsigned char not_text[] = "<score-partwise>\xFF\xFE</score-partwise>";
    static const char latin[] = "<?xml version=\"1.0\" encoding=\"ISO-8859-1\"?><a>\xE9</a>";
    tb_musicxml_options options = TB_ZERO;
    tb_musicxml_error error = TB_ZERO;
    char deep[2048] = {0};
    size_t length = 0;
    error = fail_to_read("", 0, NULL);
    TB_TEST_EXPECT_UINT(error.fault, ==, TB_MUSICXML_FAULT_TRUNCATED);
    error = fail_to_read(partwise, sizeof(partwise) - 30, NULL);
    TB_TEST_EXPECT_UINT(error.fault, ==, TB_MUSICXML_FAULT_TRUNCATED);
    TB_TEST_EXPECT_UINT(error.result, ==, TB_MUSICXML_INVALID);
    TB_TEST_EXPECT_UINT(error.line, ==, 6);
    error = fail_to_read("<a>\n</b>", 8, NULL);
    TB_TEST_EXPECT_UINT(error.fault, ==, TB_MUSICXML_FAULT_MARKUP);
    TB_TEST_EXPECT_UINT(error.line, ==, 2);
    TB_TEST_EXPECT_STRING(error.element, ==, "a");
    error = fail_to_read(not_text, sizeof(not_text) - 1, NULL);
    TB_TEST_EXPECT_UINT(error.fault, ==, TB_MUSICXML_FAULT_ENCODING);
    error = fail_to_read(latin, sizeof(latin) - 1, NULL);
    TB_TEST_EXPECT_UINT(error.result, ==, TB_MUSICXML_UNSUPPORTED);
    options.max_length = 100;
    error = fail_to_read(partwise, sizeof(partwise) - 1, &options);
    TB_TEST_EXPECT_UINT(error.result, ==, TB_MUSICXML_TOO_LARGE);
    TB_TEST_EXPECT_UINT(error.fault, ==, TB_MUSICXML_FAULT_LIMIT);
    for (size_t index = 0; index < 300; index++)
    {
        length += tb_fmt_buffer(deep + length, sizeof(deep) - length, "<a>");
    }
    error = fail_to_read(deep, length, NULL);
    TB_TEST_EXPECT_UINT(error.result, ==, TB_MUSICXML_TOO_LARGE);
    error = fail_to_read("<score-partwise/>", 17, NULL);
    TB_TEST_EXPECT_UINT(error.fault, ==, TB_MUSICXML_FAULT_MISSING_ELEMENT);
}

TB_TEST(musicxml_score, reads_a_compressed_score)
{
    unsigned char archive[TEXT_CAPACITY] = {0};
    const size_t length = pack(container, "music/song.xml", partwise, archive, sizeof(archive));
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_score *const score = read_song(archive, length, arena);
    memset(archive, 0, sizeof(archive));
    expect_text(tb_musicxml_info_of(score)->title, "Caf\xC3\xA9");
    TB_TEST_EXPECT_UINT(tb_musicxml_measure_count(score), ==, 2);
    tb_arena_destroy(arena);
}

TB_TEST(musicxml_score, tells_what_is_wrong_with_an_archive)
{
    typedef struct archive_case
    {
        const char *container;
        const char *song;
        tb_musicxml_result result;
        tb_musicxml_fault fault;
    } archive_case;
    static const archive_case rows[] = {
        {NULL, timewise, TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_CONTAINER},
        {NULL, NULL, TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_CONTAINER},
        {container, NULL, TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_CONTAINER},
        {"<container", timewise, TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_TRUNCATED},
        {"<container><rootfiles/></container>", timewise, TB_MUSICXML_INVALID,
         TB_MUSICXML_FAULT_CONTAINER},
        {"<container><rootfiles><rootfile/></rootfiles></container>", timewise, TB_MUSICXML_INVALID,
         TB_MUSICXML_FAULT_CONTAINER},
        {"<box><rootfiles><rootfile full-path=\"music/song.xml\"/></rootfiles></box>", timewise,
         TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_CONTAINER},
        {"<container><rootfiles><rootfile full-path=\"music/song.xml\" "
         "media-type=\"application/pdf\"/></rootfiles></container>",
         timewise, TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_CONTAINER},
        {"<container><rootfiles><rootfile full-path=\"\"/></rootfiles></container>", timewise,
         TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_CONTAINER},
        {container, "", TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_TRUNCATED},
        {container, "<opus/>", TB_MUSICXML_UNSUPPORTED, TB_MUSICXML_FAULT_ROOT},
    };
    unsigned char archive[TEXT_CAPACITY] = {0};
    tb_musicxml_options options = TB_ZERO;
    tb_musicxml_error error = TB_ZERO;
    size_t length = 0;
    for (size_t index = 0; index < TB_TEST_COUNT_OF(rows); index++)
    {
        TB_TEST_CONTEXT("archive %zu", index);
        length = pack(rows[index].container, "music/song.xml", rows[index].song, archive,
                      sizeof(archive));
        error = fail_to_read(archive, length, NULL);
        TB_TEST_EXPECT_UINT(error.result, ==, rows[index].result);
        TB_TEST_EXPECT_STRING(tb_musicxml_fault_name(error.fault), ==,
                              tb_musicxml_fault_name(rows[index].fault));
    }
    /* A limit holds for what is inside, before it is taken out. */
    length = pack(container, "music/song.xml", partwise, archive, sizeof(archive));
    options.max_length = 500;
    error = fail_to_read(archive, length, &options);
    TB_TEST_EXPECT_UINT(error.result, ==, TB_MUSICXML_TOO_LARGE);
    error = fail_to_read(archive, length - 1, NULL);
    TB_TEST_EXPECT_UINT(error.fault, ==, TB_MUSICXML_FAULT_ARCHIVE);
}

/* Every damaged byte of an archive is answered. */
TB_TEST(musicxml_score, survives_damaged_archives)
{
    unsigned char archive[TEXT_CAPACITY] = {0};
    const size_t length = pack(container, "music/song.xml", timewise, archive, sizeof(archive));
    tb_arena *const arena = tb_arena_create(0);
    for (size_t at = 0; at < length; at++)
    {
        const unsigned char kept = archive[at];
        const tb_musicxml_score *score = NULL;
        tb_musicxml_result result = TB_MUSICXML_OK;
        archive[at] = (unsigned char)(kept ^ (1u << tb_test_random_below(8)));
        result = tb_musicxml_read(archive, length, NULL, arena, &score, NULL);
        TB_TEST_EXPECT((result == TB_MUSICXML_OK) == (score != NULL));
        archive[at] = kept;
        tb_arena_reset(arena);
    }
    tb_arena_destroy(arena);
}

/* An `.mxl` file, with each allocation refused in turn. */
TB_TEST(musicxml_score, an_archive_without_memory_is_reported)
{
    unsigned char archive[TEXT_CAPACITY] = {0};
    const size_t length = pack(container, "music/song.xml", partwise, archive, sizeof(archive));
    tb_arena *const arena = tb_arena_create(0);
    tb_test_allocator tracker = TB_ZERO;
    const tb_allocator allocator = tb_test_allocator_start(&tracker);
    tb_musicxml_result result = TB_MUSICXML_NO_MEMORY;
    size_t successes = 0;
    for (; result == TB_MUSICXML_NO_MEMORY && successes < 200; successes++)
    {
        tb_musicxml_options options = TB_ZERO;
        tb_musicxml_error error = TB_ZERO;
        const tb_musicxml_score *score = NULL;
        TB_TEST_CONTEXT("%zu allocations", successes);
        options.allocator = &allocator;
        tb_test_allocator_fail_after(&tracker, successes);
        result = tb_musicxml_read(archive, length, &options, arena, &score, &error);
        TB_TEST_EXPECT((result == TB_MUSICXML_OK) == (score != NULL));
        TB_TEST_EXPECT(result != TB_MUSICXML_NO_MEMORY || error.fault == TB_MUSICXML_FAULT_MEMORY);
        TB_TEST_EXPECT_UINT(tracker.live_block_count, ==, 0);
        TB_TEST_EXPECT_UINT(tracker.violation_count, ==, 0);
        tb_arena_reset(arena);
    }
    TB_TEST_EXPECT_UINT(result, ==, TB_MUSICXML_OK);
    TB_TEST_EXPECT_UINT(successes, >, 10);
    tb_arena_destroy(arena);
}

/* Arenas of every size up to the first that is enough, and an allocator that gives nothing. */
TB_TEST(musicxml_score, reports_running_out_of_memory)
{
    static unsigned char room[1 << 18];
    tb_test_allocator tracker = TB_ZERO;
    tb_allocator allocator = TB_ZERO;
    tb_musicxml_options options = TB_ZERO;
    tb_musicxml_error error = TB_ZERO;
    tb_musicxml_result result = TB_MUSICXML_NO_MEMORY;
    size_t refused = 0;
    for (size_t size = 1024; result == TB_MUSICXML_NO_MEMORY && size <= sizeof(room); size += 512)
    {
        tb_arena *const arena = tb_arena_create_fixed(room, size);
        const tb_musicxml_score *score = NULL;
        result = tb_musicxml_read(partwise, sizeof(partwise) - 1, NULL, arena, &score, &error);
        TB_TEST_EXPECT((result == TB_MUSICXML_OK) == (score != NULL));
        refused += result == TB_MUSICXML_NO_MEMORY ? 1 : 0;
        tb_arena_destroy(arena);
    }
    TB_TEST_EXPECT_UINT(result, ==, TB_MUSICXML_OK);
    TB_TEST_EXPECT_UINT(refused, >, 4);
    allocator = tb_test_allocator_start(&tracker);
    options.allocator = &allocator;
    tb_test_allocator_fail_after(&tracker, 0);
    error = fail_to_read(partwise, sizeof(partwise) - 1, &options);
    TB_TEST_EXPECT_UINT(error.result, ==, TB_MUSICXML_NO_MEMORY);
    tb_test_allocator_stop_failing(&tracker);
    /* What is borrowed is given back, whether or not the score is read. */
    {
        unsigned char archive[TEXT_CAPACITY] = {0};
        const size_t length = pack(container, "music/song.xml", partwise, archive, sizeof(archive));
        tb_arena *const arena = tb_arena_create(0);
        const tb_musicxml_score *score = NULL;
        TB_TEST_EXPECT_UINT(tb_musicxml_read(archive, length, &options, arena, &score, NULL), ==,
                            TB_MUSICXML_OK);
        TB_TEST_EXPECT_UINT(tracker.live_block_count, ==, 0);
        (void)fail_to_read(archive, length - 1, &options);
        TB_TEST_EXPECT_UINT(tracker.live_block_count, ==, 0);
        TB_TEST_EXPECT_UINT(tracker.violation_count, ==, 0);
        tb_arena_destroy(arena);
    }
}
