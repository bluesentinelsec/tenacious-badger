/* Scores written: one that was read comes back the same, whole and as a draft, and out of an
 * archive; a draft made from nothing; each change of a draft; what is no score refused with nothing
 * written; and a stream that fails. */
#include "badger/arena.h"
#include "badger/language.h"
#include "badger/musicxml_write.h"
#include "badger/str.h"
#include "badger/stream.h"
#include "badger/test.h"
#include "badger/zip.h"

#include "musicxml_describe.h"
#include "test_data.h"

#define HEAD                                                                                       \
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"                                                 \
    "<!DOCTYPE score-partwise PUBLIC \"-//Recordare//DTD MusicXML 4.0 Partwise//EN\" "             \
    "\"http://www.musicxml.org/dtds/partwise.dtd\">\n"

extern const tb_test_file tb_musicxml_files[];
extern const size_t tb_musicxml_files_count;
extern const tb_test_file tb_musicxml_write_files[];
extern const size_t tb_musicxml_write_files_count;

/* ---------------------------------------------------------------------------
 * Helpers.
 * ------------------------------------------------------------------------- */

typedef struct written
{
    tb_arena *arena;
    tb_stream stream;
    tb_musicxml_error error;
} written;

static void start(written *output)
{
    output->arena = tb_arena_create(0);
    tb_stream_open_buffer(NULL, &output->stream);
}

static void finish(written *output)
{
    (void)tb_stream_close(&output->stream);
    tb_arena_destroy(output->arena);
}

static tb_text text_of(const written *output)
{
    size_t length = 0;
    const unsigned char *const bytes = tb_stream_buffer_bytes(&output->stream, &length);
    return tb_text_make((const char *)bytes, length);
}

static const tb_musicxml_score *read_score(tb_arena *arena, const void *bytes, size_t length)
{
    const tb_musicxml_score *score = NULL;
    tb_musicxml_error error = TB_ZERO;
    (void)tb_musicxml_read(bytes, length, NULL, arena, &score, &error);
    TB_TEST_CONTEXT("%s: <%s> %s='%s', line %zu", error.reason, error.element, error.attribute,
                    error.value, error.line);
    TB_TEST_REQUIRE(score != NULL);
    return score;
}

/* Read what was written, and expect it to say what a score does. */
static void expect_same(const written *output, const tb_musicxml_score *score, bool with_details)
{
    const tb_text bytes = text_of(output);
    const tb_musicxml_score *const again = read_score(output->arena, bytes.bytes, bytes.length);
    tb_text_builder expected = TB_ZERO;
    tb_text_builder actual = TB_ZERO;
    tb_text_builder_init(&expected, NULL);
    tb_text_builder_init(&actual, NULL);
    musicxml_describe(score, with_details, &expected);
    musicxml_describe(again, with_details, &actual);
    TB_TEST_EXPECT_STRING(tb_text_builder_cstr(&actual), ==, tb_text_builder_cstr(&expected));
    tb_text_builder_release(&expected);
    tb_text_builder_release(&actual);
}

static bool is_score(const tb_test_file *file)
{
    const tb_text name = tb_text_from_cstr(file->name);
    return tb_text_find(name, 0, name.length, TB_TEXT(".musicxml")) != TB_TEXT_NOT_FOUND;
}

static void expect_trips(const tb_test_file *file)
{
    static const tb_musicxml_file kinds[] = {TB_MUSICXML_FILE_PLAIN, TB_MUSICXML_FILE_COMPRESSED};
    TB_TEST_CONTEXT("%s", file->name);
    for (size_t kind = 0; kind < 2; kind++)
    {
        written whole = TB_ZERO;
        written drafted = TB_ZERO;
        tb_musicxml_draft draft = TB_ZERO;
        start(&whole);
        start(&drafted);
        const tb_musicxml_score *const score = read_score(whole.arena, file->bytes, file->length);
        TB_TEST_EXPECT_INT(tb_musicxml_write(score, kinds[kind], &whole.stream), ==,
                           TB_MUSICXML_OK);
        expect_same(&whole, score, true);
        tb_musicxml_draft_of(score, drafted.arena, &draft);
        TB_TEST_EXPECT_INT(
            tb_musicxml_write_draft(&draft, kinds[kind], &drafted.stream, &drafted.error), ==,
            TB_MUSICXML_OK);
        expect_same(&drafted, score, true);
        finish(&whole);
        finish(&drafted);
    }
}

/* ---------------------------------------------------------------------------
 * A score that was read.
 * ------------------------------------------------------------------------- */

/* Nothing that the engine reads of a score is lost by writing it, in either way, nor are beams,
 * stems and what is in the elements of signs. */
TB_TEST(musicxml_write, a_score_comes_back_the_same)
{
    size_t count = 0;
    for (size_t index = 0; index < tb_musicxml_files_count; index++)
    {
        if (is_score(&tb_musicxml_files[index]))
        {
            expect_trips(&tb_musicxml_files[index]);
            count++;
        }
    }
    for (size_t index = 0; index < tb_musicxml_write_files_count; index++)
    {
        expect_trips(&tb_musicxml_write_files[index]);
        count++;
    }
    TB_TEST_EXPECT_UINT(count, ==, 4);
}

/* A whole score keeps what the engine knows nothing of; a draft leaves the layout to whoever opens
 * it, and says so of nothing else. */
TB_TEST(musicxml_write, the_layout_is_kept_by_a_whole_score)
{
    const tb_test_file *const file = &tb_musicxml_write_files[0];
    written whole = TB_ZERO;
    start(&whole);
    const tb_musicxml_score *const score = read_score(whole.arena, file->bytes, file->length);
    TB_TEST_EXPECT_INT(tb_musicxml_write(score, TB_MUSICXML_FILE_PLAIN, &whole.stream), ==,
                       TB_MUSICXML_OK);
    const tb_text text = text_of(&whole);
    TB_TEST_EXPECT(
        tb_text_find(text, 0, text.length, TB_TEXT("<system-distance>90</system-distance>")) !=
        TB_TEXT_NOT_FOUND);
    finish(&whole);
}

/* The archive is as the format asks: its kind first and not compressed, then where the score is. */
TB_TEST(musicxml_write, an_archive_says_what_it_is)
{
    static const char kind[] = "mimetypeapplication/vnd.recordare.musicxml";
    const size_t name_at = 30;
    const tb_test_file *const file = &tb_musicxml_write_files[0];
    written whole = TB_ZERO;
    start(&whole);
    const tb_musicxml_score *const score = read_score(whole.arena, file->bytes, file->length);
    TB_TEST_EXPECT_INT(tb_musicxml_write(score, TB_MUSICXML_FILE_COMPRESSED, &whole.stream), ==,
                       TB_MUSICXML_OK);
    const tb_text text = text_of(&whole);
    TB_TEST_REQUIRE(text.length > name_at + sizeof(kind));
    TB_TEST_EXPECT_BYTES(kind, text.bytes + name_at, sizeof(kind) - 1);
    TB_TEST_EXPECT(text.length < file->length / 2);
    finish(&whole);
}

/* ---------------------------------------------------------------------------
 * A draft made from nothing.
 * ------------------------------------------------------------------------- */

static tb_fraction quarters(int64_t count)
{
    return TB_LITERAL(tb_fraction){count, 1};
}

/* The exact text of the smallest score, whose note is zeros but for its pitch and its length. */
TB_TEST(musicxml_write, one_note)
{
    tb_musicxml_note note = {.step = 'C', .octave = 4, .duration = {4, 1}};
    tb_musicxml_measure measure = {.length = {4, 1}};
    tb_musicxml_draft_part part = {.name = TB_TEXT_INIT("Music"), .notes = &note, .note_count = 1};
    const tb_musicxml_draft draft = {
        .parts = &part, .part_count = 1, .measures = &measure, .measure_count = 1};
    written output = TB_ZERO;
    start(&output);
    TB_TEST_EXPECT_INT(
        tb_musicxml_write_draft(&draft, TB_MUSICXML_FILE_PLAIN, &output.stream, NULL), ==,
        TB_MUSICXML_OK);
    TB_TEST_REQUIRE(tb_stream_write_all(&output.stream, "", 1) == TB_STREAM_OK);
    TB_TEST_EXPECT_STRING(text_of(&output).bytes, ==,
                          HEAD "<score-partwise version=\"4.0\">\n"
                               "  <part-list>\n"
                               "    <score-part id=\"P1\">\n"
                               "      <part-name>Music</part-name>\n"
                               "    </score-part>\n"
                               "  </part-list>\n"
                               "  <part id=\"P1\">\n"
                               "    <measure number=\"1\">\n"
                               "      <attributes>\n"
                               "        <divisions>1</divisions>\n"
                               "      </attributes>\n"
                               "      <note>\n"
                               "        <pitch>\n"
                               "          <step>C</step>\n"
                               "          <octave>4</octave>\n"
                               "        </pitch>\n"
                               "        <duration>4</duration>\n"
                               "        <voice>1</voice>\n"
                               "        <type>whole</type>\n"
                               "      </note>\n"
                               "    </measure>\n"
                               "  </part>\n"
                               "</score-partwise>\n");
    finish(&output);
}

/* A song of a program's own: two measures of a tune with a triplet, words, a slur and a tie, over a
 * second voice and a bass of another staff, with a key, a chord, a tempo and a repeat. */
static void make_song(tb_musicxml_draft *draft)
{
    static tb_musicxml_note notes[] = {
        {.step = 'E', .octave = 4, .duration = {3, 2}},
        {.step = 'C', .octave = 3, .duration = {4, 1}, .voice = TB_TEXT_INIT("3"), .staff = 2},
        {.step = 'F', .octave = 4, .alter = {1, 1}, .onset = {3, 2}, .duration = {1, 2}},
        {.step = 'G',
         .octave = 4,
         .onset = {2, 1},
         .duration = {2, 3},
         .actual_notes = 3,
         .normal_notes = 2},
        {.step = 'A',
         .octave = 4,
         .onset = {8, 3},
         .duration = {2, 3},
         .actual_notes = 3,
         .normal_notes = 2},
        {.step = 'B',
         .octave = 4,
         .onset = {10, 3},
         .duration = {2, 3},
         .actual_notes = 3,
         .normal_notes = 2,
         .begins_tie = true},
        {.step = 'B',
         .octave = 4,
         .onset = {4, 1},
         .duration = {3, 1},
         .measure = 1,
         .ends_tie = true},
        {.is_chord = true,
         .step = 'D',
         .octave = 5,
         .onset = {4, 1},
         .duration = {3, 1},
         .measure = 1},
        {.kind = TB_MUSICXML_REST,
         .onset = {4, 1},
         .duration = {1, 1},
         .measure = 1,
         .voice = TB_TEXT_INIT("2")},
        {.step = 'G',
         .octave = 4,
         .onset = {5, 1},
         .duration = {1, 1},
         .measure = 1,
         .voice = TB_TEXT_INIT("2"),
         .tremolo = TB_MUSICXML_TREMOLO_SINGLE,
         .tremolo_marks = 3,
         .has_fermata = true},
    };
    static tb_musicxml_measure measures[] = {
        {.length = {4, 1}}, {.number = TB_TEXT_INIT("2a"), .start = {4, 1}, .length = {4, 1}}};
    static tb_musicxml_span slurs[] = {{.first_note = 0, .last_note = 2}};
    static tb_musicxml_span tuplets[] = {{.first_note = 3, .last_note = 5}};
    static tb_musicxml_sign signs[] = {
        {.note = 0, .family = TB_MUSICXML_SIGN_ARTICULATION, .name = TB_TEXT_INIT("staccato")},
        {.note = 0,
         .family = TB_MUSICXML_SIGN_TECHNIQUE,
         .name = TB_TEXT_INIT("fingering"),
         .text = TB_TEXT_INIT("2")}};
    static tb_musicxml_lyric lyrics[] = {{.note = 0, .text = TB_TEXT_INIT("Oh")}};
    static tb_musicxml_key keys[] = {{.is_traditional = true, .fifths = 1}};
    static tb_musicxml_time times[] = {{.beats = 4, .beat_type = 4}};
    static tb_musicxml_clef clefs[] = {
        {.place = {.staff = 2}, .sign = TB_TEXT_INIT("F"), .line = 4}};
    static tb_musicxml_chord chords[] = {{.place = {.onset = {4, 1}, .measure = 1},
                                          .root_step = 'G',
                                          .kind = TB_MUSICXML_CHORD_DOMINANT}};
    static tb_musicxml_mark marks[] = {
        {.kind = TB_MUSICXML_MARK_METRONOME, .tempo = {90, 1}},
        {.kind = TB_MUSICXML_MARK_TEMPO, .tempo = {90, 1}},
        {.place = {.onset = {8, 1}, .measure = 1}, .kind = TB_MUSICXML_MARK_REPEAT_END}};
    static tb_musicxml_instrument instruments[] = {
        {.name = TB_TEXT_INIT("Piano"), .midi_program = 1}};
    static tb_musicxml_draft_part part = {
        .name = TB_TEXT_INIT("Piano"),
        .instruments = instruments,
        .instrument_count = 1,
        .notes = notes,
        .note_count = sizeof(notes) / sizeof(notes[0]),
        .slurs = slurs,
        .slur_count = 1,
        .tuplets = tuplets,
        .tuplet_count = 1,
        .signs = signs,
        .sign_count = 2,
        .lyrics = lyrics,
        .lyric_count = 1,
        .keys = keys,
        .key_count = 1,
        .times = times,
        .time_count = 1,
        .clefs = clefs,
        .clef_count = 1,
        .chords = chords,
        .chord_count = 1,
        .marks = marks,
        .mark_count = 3,
    };
    *draft = TB_LITERAL(tb_musicxml_draft){.info = {.title = TB_TEXT_INIT("A Song")},
                                           .parts = &part,
                                           .part_count = 1,
                                           .measures = measures,
                                           .measure_count = 2};
}

static void expect_song_notes(const tb_musicxml_score *score)
{
    size_t count = 0;
    const tb_musicxml_note *const notes = tb_musicxml_notes(score, 0, &count);
    TB_TEST_REQUIRE(count == 10);
    /* What a note lasts says what it is drawn as: a dotted quarter, and an eighth of a triplet. */
    TB_TEST_EXPECT_INT(notes[0].type, ==, TB_MUSICXML_TYPE_QUARTER);
    TB_TEST_EXPECT_UINT(notes[0].dots, ==, 1);
    TB_TEST_EXPECT_INT(notes[3].type, ==, TB_MUSICXML_TYPE_QUARTER);
    TB_TEST_EXPECT_UINT(notes[3].actual_notes, ==, 3);
    TB_TEST_EXPECT_UINT(notes[1].staff, ==, 2);
    TB_TEST_EXPECT_INT(tb_fraction_compare(quarters(66), notes[2].sounding), ==, 0);
    TB_TEST_EXPECT_UINT(notes[5].tied_to, ==, 6);
    TB_TEST_EXPECT(notes[7].is_chord);
    TB_TEST_EXPECT_INT(notes[8].kind, ==, TB_MUSICXML_REST);
    TB_TEST_EXPECT_INT(notes[9].tremolo, ==, TB_MUSICXML_TREMOLO_SINGLE);
    TB_TEST_EXPECT_UINT(notes[9].tremolo_marks, ==, 3);
    TB_TEST_EXPECT(notes[9].has_fermata);
}

TB_TEST(musicxml_write, a_song_made_from_nothing)
{
    tb_musicxml_draft draft = TB_ZERO;
    written output = TB_ZERO;
    size_t count = 0;
    start(&output);
    make_song(&draft);
    TB_TEST_REQUIRE(tb_musicxml_write_draft(&draft, TB_MUSICXML_FILE_PLAIN, &output.stream,
                                            &output.error) == TB_MUSICXML_OK);
    const tb_text text = text_of(&output);
    const tb_musicxml_score *const score = read_score(output.arena, text.bytes, text.length);
    TB_TEST_EXPECT(tb_text_equal(TB_TEXT("A Song"), tb_musicxml_info_of(score)->title));
    expect_song_notes(score);
    const tb_musicxml_span *const slurs = tb_musicxml_slurs(score, 0, &count);
    TB_TEST_REQUIRE(count == 1);
    TB_TEST_EXPECT_UINT(slurs[0].last_note, ==, 2);
    (void)tb_musicxml_signs(score, 0, &count);
    TB_TEST_EXPECT_UINT(count, ==, 4);
    const tb_musicxml_mark *const marks = tb_musicxml_marks(score, 0, &count);
    TB_TEST_REQUIRE(count == 3);
    TB_TEST_EXPECT(tb_text_equal(TB_TEXT("90"), marks[0].text));
    TB_TEST_EXPECT_INT(marks[2].kind, ==, TB_MUSICXML_MARK_REPEAT_END);
    TB_TEST_EXPECT_UINT(marks[2].count, ==, 2);
    const tb_musicxml_chord *const chords = tb_musicxml_chords(score, 0, &count);
    TB_TEST_REQUIRE(count == 1);
    TB_TEST_EXPECT_UINT(chords[0].tone_count, ==, 4);
    const tb_musicxml_instrument *const instruments = tb_musicxml_instruments(score, 0, &count);
    TB_TEST_REQUIRE(count == 1);
    TB_TEST_EXPECT(tb_text_equal(TB_TEXT("P1-I1"), instruments[0].id));
    /* Zeroed, it says nothing of how loud it is, and is not silent. */
    TB_TEST_EXPECT_INT(tb_fraction_compare(quarters(100), instruments[0].volume), ==, 0);
    finish(&output);
}

/* ---------------------------------------------------------------------------
 * A draft that is changed.
 * ------------------------------------------------------------------------- */

/* What a program sets is what is written, whatever the element that it was read from says, and what
 * it did not touch stays. */
TB_TEST(musicxml_write, a_change_is_written)
{
    const tb_test_file *const file = &tb_musicxml_write_files[0];
    tb_musicxml_draft draft = TB_ZERO;
    written output = TB_ZERO;
    size_t count = 0;
    start(&output);
    tb_musicxml_draft_of(read_score(output.arena, file->bytes, file->length), output.arena, &draft);
    tb_musicxml_draft_part *const part = &draft.parts[0];
    size_t accented = 0;
    while (!tb_text_equal(part->signs[accented].name, TB_TEXT("accent")))
    {
        accented++;
    }
    const size_t note = part->signs[accented].note;
    part->signs[accented].name = TB_TEXT("tenuto");
    part->notes[note].octave = 6;
    part->notes[note].accidental = TB_TEXT("");
    part->notes[note].notehead = TB_TEXT("diamond");
    part->name = TB_TEXT("Organ");
    part->lyric_count = 0;
    draft.info.movement_title = TB_TEXT("Changed");
    TB_TEST_REQUIRE(tb_musicxml_write_draft(&draft, TB_MUSICXML_FILE_PLAIN, &output.stream,
                                            &output.error) == TB_MUSICXML_OK);
    const tb_text text = text_of(&output);
    const tb_musicxml_score *const score = read_score(output.arena, text.bytes, text.length);
    const tb_musicxml_note *const notes = tb_musicxml_notes(score, 0, &count);
    TB_TEST_REQUIRE(count == part->note_count);
    TB_TEST_EXPECT_INT(notes[note].octave, ==, 6);
    TB_TEST_EXPECT_UINT(notes[note].accidental.length, ==, 0);
    TB_TEST_EXPECT(tb_text_equal(TB_TEXT("diamond"), notes[note].notehead));
    TB_TEST_EXPECT(tb_xml_child(tb_musicxml_document(score), notes[note].node, TB_TEXT("beam")) !=
                   TB_XML_NO_NODE);
    const tb_musicxml_sign *const signs = tb_musicxml_signs(score, 0, &count);
    TB_TEST_REQUIRE(count == part->sign_count);
    TB_TEST_EXPECT(tb_text_equal(TB_TEXT("tenuto"), signs[accented].name));
    (void)tb_musicxml_lyrics(score, 0, &count);
    TB_TEST_EXPECT_UINT(count, ==, 0);
    TB_TEST_EXPECT(tb_text_equal(TB_TEXT("Changed"), tb_musicxml_info_of(score)->title));
    finish(&output);
}

/* Without the document it was read from, a draft says what its fields do, but for what no field
 * holds, which is refused rather than written as something else. */
TB_TEST(musicxml_write, a_draft_without_its_source)
{
    tb_musicxml_draft draft = TB_ZERO;
    written output = TB_ZERO;
    start(&output);
    for (size_t index = 0; index < tb_musicxml_files_count; index++)
    {
        const tb_test_file *const file = &tb_musicxml_files[index];
        if (is_score(file))
        {
            written bare = TB_ZERO;
            start(&bare);
            const tb_musicxml_score *const score =
                read_score(bare.arena, file->bytes, file->length);
            tb_musicxml_draft_of(score, bare.arena, &draft);
            draft.source = NULL;
            TB_TEST_EXPECT_INT(
                tb_musicxml_write_draft(&draft, TB_MUSICXML_FILE_PLAIN, &bare.stream, &bare.error),
                ==, TB_MUSICXML_OK);
            expect_same(&bare, score, false);
            finish(&bare);
        }
    }
    tb_musicxml_draft_of(read_score(output.arena, tb_musicxml_write_files[0].bytes,
                                    tb_musicxml_write_files[0].length),
                         output.arena, &draft);
    draft.source = NULL;
    TB_TEST_EXPECT_INT(
        tb_musicxml_write_draft(&draft, TB_MUSICXML_FILE_PLAIN, &output.stream, &output.error), ==,
        TB_MUSICXML_INVALID);
    TB_TEST_EXPECT_STRING(output.error.reason, ==,
                          "a time signature of several fractions needs its element in the source");
    TB_TEST_EXPECT_UINT(text_of(&output).length, ==, 0);
    finish(&output);
}

/* ---------------------------------------------------------------------------
 * What is refused.
 * ------------------------------------------------------------------------- */

/* Expect a draft to be refused for a reason, and nothing to be written. */
static void expect_refused(const tb_musicxml_draft *draft, tb_musicxml_result result,
                           const char *reason)
{
    written output = TB_ZERO;
    start(&output);
    TB_TEST_CONTEXT("%s", reason);
    TB_TEST_EXPECT_INT(
        tb_musicxml_write_draft(draft, TB_MUSICXML_FILE_COMPRESSED, &output.stream, &output.error),
        ==, result);
    TB_TEST_EXPECT_INT(output.error.result, ==, result);
    TB_TEST_EXPECT_STRING(output.error.reason, ==, reason);
    TB_TEST_EXPECT_UINT(text_of(&output).length, ==, 0);
    finish(&output);
}

/* A copy of the song whose arrays may be spoiled. */
static tb_musicxml_draft copy_song(tb_arena *arena)
{
    tb_musicxml_draft song = TB_ZERO;
    tb_musicxml_draft copy = TB_ZERO;
    tb_stream stream = TB_ZERO;
    size_t length = 0;
    make_song(&song);
    tb_stream_open_buffer(NULL, &stream);
    TB_TEST_REQUIRE(tb_musicxml_write_draft(&song, TB_MUSICXML_FILE_PLAIN, &stream, NULL) ==
                    TB_MUSICXML_OK);
    const unsigned char *const bytes = tb_stream_buffer_bytes(&stream, &length);
    tb_musicxml_draft_of(read_score(arena, bytes, length), arena, &copy);
    (void)tb_stream_close(&stream);
    return copy;
}

TB_TEST(musicxml_write, what_is_no_score_is_refused)
{
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_draft empty = TB_ZERO;
    tb_musicxml_draft draft = copy_song(arena);
    expect_refused(&empty, TB_MUSICXML_INVALID, "a score has a part and a measure");
    draft.measures[1].start = quarters(5);
    expect_refused(&draft, TB_MUSICXML_INVALID,
                   "a measure does not start where the one before it ends");
    draft = copy_song(arena);
    draft.measures[1].length = quarters(INT64_MAX);
    expect_refused(&draft, TB_MUSICXML_TOO_LARGE, "the score is longer than can be counted");
    draft = copy_song(arena);
    draft.parts[0].notes[0].measure = 1;
    draft.parts[0].notes[0].onset = quarters(4);
    expect_refused(&draft, TB_MUSICXML_INVALID,
                   "the notes are not in the order of the score's measures");
    draft = copy_song(arena);
    draft.parts[0].notes[9].measure = 2;
    expect_refused(&draft, TB_MUSICXML_INVALID,
                   "the notes are not in the order of the score's measures");
    draft = copy_song(arena);
    draft.parts[0].notes[9].onset = quarters(1);
    expect_refused(&draft, TB_MUSICXML_INVALID, "a note begins before its measure does");
    draft = copy_song(arena);
    draft.parts[0].marks[2].place.measure = 7;
    expect_refused(&draft, TB_MUSICXML_INVALID,
                   "a change or a mark is in no measure, or begins before its measure does");
    draft = copy_song(arena);
    draft.parts[0].name = TB_TEXT("\x01");
    expect_refused(&draft, TB_MUSICXML_INVALID, "a text of the draft has what XML cannot hold");
    tb_arena_destroy(arena);
}

/* What the schema does not allow is found in the text, and placed. */
TB_TEST(musicxml_write, what_the_schema_refuses_is_named)
{
    tb_musicxml_draft draft = TB_ZERO;
    written output = TB_ZERO;
    start(&output);
    draft = copy_song(output.arena);
    draft.parts[0].notes[2].accidental = TB_TEXT("sharpest");
    TB_TEST_EXPECT_INT(
        tb_musicxml_write_draft(&draft, TB_MUSICXML_FILE_PLAIN, &output.stream, &output.error), ==,
        TB_MUSICXML_INVALID);
    TB_TEST_EXPECT_STRING(output.error.element, ==, "accidental");
    TB_TEST_EXPECT_STRING(output.error.value, ==, "sharpest");
    TB_TEST_EXPECT_STRING(output.error.measure, ==, "1");
    TB_TEST_EXPECT_UINT(text_of(&output).length, ==, 0);
    finish(&output);
}

/* Times whose denominators have no common multiple that can be counted. */
TB_TEST(musicxml_write, times_that_no_divisions_hold)
{
    const int64_t primes[] = {2147483647, 2147483629, 2147483587};
    tb_arena *const arena = tb_arena_create(0);
    tb_musicxml_draft draft = copy_song(arena);
    for (size_t index = 0; index < 3; index++)
    {
        draft.parts[0].notes[index].duration = TB_LITERAL(tb_fraction){1, primes[index]};
    }
    expect_refused(&draft, TB_MUSICXML_TOO_LARGE,
                   "no count of divisions holds every time of the part");
    tb_arena_destroy(arena);
}

/* ---------------------------------------------------------------------------
 * A stream that fails.
 * ------------------------------------------------------------------------- */

TB_TEST(musicxml_write, a_stream_that_is_full)
{
    static const tb_musicxml_file kinds[] = {TB_MUSICXML_FILE_PLAIN, TB_MUSICXML_FILE_COMPRESSED};
    const tb_test_file *const file = &tb_musicxml_write_files[0];
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_score *const score = read_score(arena, file->bytes, file->length);
    tb_musicxml_draft draft = TB_ZERO;
    tb_musicxml_draft_of(score, arena, &draft);
    for (size_t kind = 0; kind < 2; kind++)
    {
        unsigned char room[100] = {0};
        tb_stream small = TB_ZERO;
        tb_stream_open_memory(room, sizeof(room), NULL, &small);
        TB_TEST_EXPECT_INT(tb_musicxml_write(score, kinds[kind], &small), ==,
                           TB_MUSICXML_OUTPUT_FAILED);
        (void)tb_stream_close(&small);
        tb_stream_open_memory(room, sizeof(room), NULL, &small);
        TB_TEST_EXPECT_INT(tb_musicxml_write_draft(&draft, kinds[kind], &small, NULL), ==,
                           TB_MUSICXML_OUTPUT_FAILED);
        (void)tb_stream_close(&small);
    }
    tb_arena_destroy(arena);
}
