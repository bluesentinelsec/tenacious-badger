/* What is written at notes: signs of every family, and lyrics in all the
 * shapes the format has for them. */
#include "badger/arena.h"
#include "badger/fmt.h"
#include "badger/musicxml.h"
#include "badger/test.h"

#include <stdint.h>

#define TEXT_CAPACITY ((size_t)16384)
#define BEFORE "<note><pitch><step>C</step><octave>4</octave></pitch><duration>1</duration>"
#define NOTE(rest) BEFORE rest "</note>"
#define SIGNS(signs) NOTE("<notations>" signs "</notations>")

static const tb_musicxml_score *read_score(const char *notes, tb_arena *arena)
{
    static char text[TEXT_CAPACITY];
    const tb_musicxml_score *score = NULL;
    tb_musicxml_error error = TB_ZERO;
    const size_t length = tb_fmt_buffer(
        text, sizeof(text),
        "<score-partwise version=\"4.0\"><part-list><score-part id=\"P1\"><part-name>A</part-name>"
        "</score-part></part-list><part id=\"P1\"><measure number=\"1\">%s</measure></part>"
        "</score-partwise>",
        notes);
    (void)tb_musicxml_read(text, length, NULL, arena, &score, &error);
    TB_TEST_CONTEXT("%zu:%zu %s %s", error.line, error.column, error.element, error.reason);
    TB_TEST_REQUIRE(score != NULL);
    return score;
}

typedef struct expected_sign
{
    size_t note;
    tb_musicxml_sign_family family;
    const char *name;
    const char *text;
    tb_musicxml_end end;
    uint32_t number;
} expected_sign;

static void expect_signs(const tb_musicxml_score *score, const expected_sign *expected,
                         size_t expected_count)
{
    size_t count = 0;
    const tb_musicxml_sign *const signs = tb_musicxml_signs(score, 0, &count);
    TB_TEST_REQUIRE_UINT(count, ==, expected_count);
    for (size_t index = 0; index < count; index++)
    {
        TB_TEST_CONTEXT("sign %zu, %s", index, expected[index].name);
        TB_TEST_EXPECT_UINT(signs[index].note, ==, expected[index].note);
        TB_TEST_EXPECT_UINT(signs[index].family, ==, expected[index].family);
        TB_TEST_EXPECT(tb_text_equal(signs[index].name, tb_text_from_cstr(expected[index].name)));
        TB_TEST_EXPECT(tb_text_equal(signs[index].text, tb_text_from_cstr(expected[index].text)));
        TB_TEST_EXPECT_UINT(signs[index].end, ==, expected[index].end);
        TB_TEST_EXPECT_UINT(signs[index].number, ==, expected[index].number);
        TB_TEST_EXPECT(tb_text_equal(tb_xml_name(tb_musicxml_document(score), signs[index].node),
                                     signs[index].name));
    }
}

TB_TEST(musicxml_signs, tells_the_signs_of_every_family)
{
    static const expected_sign expected[] = {
        {0, TB_MUSICXML_SIGN_ARTICULATION, "staccato", "", TB_MUSICXML_END_NONE, 1},
        {0, TB_MUSICXML_SIGN_ARTICULATION, "breath-mark", "comma", TB_MUSICXML_END_NONE, 1},
        {0, TB_MUSICXML_SIGN_TECHNIQUE, "fingering", "3", TB_MUSICXML_END_NONE, 1},
        {0, TB_MUSICXML_SIGN_TECHNIQUE, "string", "2", TB_MUSICXML_END_NONE, 1},
        {1, TB_MUSICXML_SIGN_ORNAMENT, "trill-mark", "", TB_MUSICXML_END_NONE, 1},
        {1, TB_MUSICXML_SIGN_ACCIDENTAL, "accidental-mark", "sharp", TB_MUSICXML_END_NONE, 1},
        {1, TB_MUSICXML_SIGN_ORNAMENT, "wavy-line", "", TB_MUSICXML_END_START, 2},
        {1, TB_MUSICXML_SIGN_DYNAMICS, "sfz", "", TB_MUSICXML_END_NONE, 1},
        {1, TB_MUSICXML_SIGN_DYNAMICS, "other-dynamics", "sub. p", TB_MUSICXML_END_NONE, 1},
        {2, TB_MUSICXML_SIGN_ORNAMENT, "wavy-line", "", TB_MUSICXML_END_CONTINUE, 2},
        {2, TB_MUSICXML_SIGN_ARPEGGIO, "arpeggiate", "", TB_MUSICXML_END_NONE, 3},
        {2, TB_MUSICXML_SIGN_GLIDE, "slide", "gliss.", TB_MUSICXML_END_START, 1},
        {3, TB_MUSICXML_SIGN_ORNAMENT, "wavy-line", "", TB_MUSICXML_END_STOP, 2},
        {3, TB_MUSICXML_SIGN_GLIDE, "slide", "", TB_MUSICXML_END_STOP, 1},
        {3, TB_MUSICXML_SIGN_FERMATA, "fermata", "angled", TB_MUSICXML_END_NONE, 1},
        {3, TB_MUSICXML_SIGN_ACCIDENTAL, "accidental-mark", "flat", TB_MUSICXML_END_NONE, 1},
        {3, TB_MUSICXML_SIGN_OTHER, "other-notation", "odd", TB_MUSICXML_END_NONE, 1},
    };
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_score *const score = read_score(
        SIGNS("<articulations><staccato/><breath-mark>comma</breath-mark></articulations>"
              "<technical><fingering>3</fingering><string>2</string></technical>")
            SIGNS("<ornaments><trill-mark/><accidental-mark>sharp</accidental-mark>"
                  "<wavy-line type=\"start\" number=\"2\"/></ornaments>"
                  "<dynamics><sfz/><other-dynamics>sub. p</other-dynamics></dynamics>")
                SIGNS("<ornaments><wavy-line type=\"continue\" number=\"2\"/></ornaments>"
                      "<arpeggiate number=\"3\"/><slide type=\"start\">gliss.</slide>")
                    SIGNS("<ornaments><wavy-line type=\"stop\" number=\"2\"/></ornaments>"
                          "<slide type=\"stop\"/><fermata>angled</fermata>"
                          "<accidental-mark>flat</accidental-mark>"
                          "<other-notation type=\"single\">odd</other-notation>"),
        arena);
    expect_signs(score, expected, TB_TEST_COUNT_OF(expected));
    tb_arena_destroy(arena);
}

/* Ties, slurs and tuplets are given elsewhere, and a file writes voices one after another. */
TB_TEST(musicxml_signs, are_in_the_order_of_the_notes)
{
    static const expected_sign expected[] = {
        {0, TB_MUSICXML_SIGN_ARTICULATION, "accent", "", TB_MUSICXML_END_NONE, 1},
        {1, TB_MUSICXML_SIGN_ARTICULATION, "tenuto", "", TB_MUSICXML_END_NONE, 1},
        {2, TB_MUSICXML_SIGN_ARTICULATION, "stress", "", TB_MUSICXML_END_NONE, 1},
    };
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_score *const score = read_score(
        SIGNS("<slur type=\"start\"/><articulations><accent/></articulations>")
            SIGNS("<slur type=\"stop\"/><articulations><stress/></articulations>") "<backup><"
                                                                                   "duration>2</"
                                                                                   "duration></"
                                                                                   "backup>" SIGNS(
                                                                                       "<articulati"
                                                                                       "ons><"
                                                                                       "tenuto/></"
                                                                                       "articulatio"
                                                                                       "ns>"),
        arena);
    expect_signs(score, expected, TB_TEST_COUNT_OF(expected));
    tb_arena_destroy(arena);
}

typedef struct expected_lyric
{
    size_t note;
    tb_musicxml_lyric_kind kind;
    const char *verse;
    const char *text;
    tb_musicxml_syllable syllable;
    bool is_elided;
    bool is_same_syllable;
    bool has_line;
    tb_musicxml_end line_end;
} expected_lyric;

TB_TEST(musicxml_signs, tells_what_is_sung)
{
    static const expected_lyric expected[] = {
        {0, TB_MUSICXML_LYRIC_TEXT, "1", "Hal", TB_MUSICXML_SYLLABLE_BEGIN, false, false, false,
         TB_MUSICXML_END_NONE},
        {0, TB_MUSICXML_LYRIC_TEXT, "2", "See", TB_MUSICXML_SYLLABLE_SINGLE, false, false, false,
         TB_MUSICXML_END_NONE},
        {1, TB_MUSICXML_LYRIC_TEXT, "1", "le", TB_MUSICXML_SYLLABLE_MIDDLE, false, false, false,
         TB_MUSICXML_END_NONE},
        /* Two syllables on one note: the end of one word and another word. */
        {2, TB_MUSICXML_LYRIC_TEXT, "1", "lu", TB_MUSICXML_SYLLABLE_END, false, false, false,
         TB_MUSICXML_END_NONE},
        {2, TB_MUSICXML_LYRIC_TEXT, "1", "a", TB_MUSICXML_SYLLABLE_SINGLE, true, false, true,
         TB_MUSICXML_END_NONE},
        {3, TB_MUSICXML_LYRIC_LINE, "1", "", TB_MUSICXML_SYLLABLE_SINGLE, false, false, true,
         TB_MUSICXML_END_STOP},
        {4, TB_MUSICXML_LYRIC_TEXT, "1", "O", TB_MUSICXML_SYLLABLE_SINGLE, false, false, false,
         TB_MUSICXML_END_NONE},
        {4, TB_MUSICXML_LYRIC_TEXT, "1", "h", TB_MUSICXML_SYLLABLE_SINGLE, false, true, false,
         TB_MUSICXML_END_NONE},
        {5, TB_MUSICXML_LYRIC_LAUGHING, "1", "", TB_MUSICXML_SYLLABLE_SINGLE, false, false, false,
         TB_MUSICXML_END_NONE},
        {6, TB_MUSICXML_LYRIC_HUMMING, "1", "", TB_MUSICXML_SYLLABLE_SINGLE, false, false, false,
         TB_MUSICXML_END_NONE},
    };
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_score *const score = read_score(
        NOTE("<lyric><syllabic>begin</syllabic><text>Hal</text></lyric>"
             "<lyric number=\"2\" name=\"verse\" time-only=\"2\"><text>See</text></lyric>")
            NOTE("<lyric><syllabic>middle</syllabic><text>le</text></lyric>")
                NOTE("<lyric><syllabic>end</syllabic><text>lu</text><elision>_</elision>"
                     "<text>a</text><extend type=\"start\"/></lyric>")
                    NOTE("<lyric><extend type=\"stop\"/></lyric>")
                        NOTE("<lyric><text>O</text><text>h</text></lyric>")
                            NOTE("<lyric><laughing/></lyric>") NOTE("<lyric><humming/></lyric>"),
        arena);
    size_t count = 0;
    const tb_musicxml_lyric *const lyrics = tb_musicxml_lyrics(score, 0, &count);
    TB_TEST_REQUIRE_UINT(count, ==, TB_TEST_COUNT_OF(expected));
    for (size_t index = 0; index < count; index++)
    {
        const expected_lyric *const want = &expected[index];
        const tb_musicxml_lyric *const lyric = &lyrics[index];
        TB_TEST_CONTEXT("lyric %zu", index);
        TB_TEST_EXPECT_UINT(lyric->note, ==, want->note);
        TB_TEST_EXPECT_UINT(lyric->kind, ==, want->kind);
        TB_TEST_EXPECT(tb_text_equal(lyric->verse, tb_text_from_cstr(want->verse)));
        TB_TEST_EXPECT(tb_text_equal(lyric->text, tb_text_from_cstr(want->text)));
        TB_TEST_EXPECT_UINT(lyric->syllable, ==, want->syllable);
        TB_TEST_EXPECT_UINT(lyric->is_elided, ==, want->is_elided);
        TB_TEST_EXPECT_UINT(lyric->is_same_syllable, ==, want->is_same_syllable);
        TB_TEST_EXPECT_UINT(lyric->has_line, ==, want->has_line);
        TB_TEST_EXPECT_UINT(lyric->line_end, ==, want->line_end);
    }
    TB_TEST_EXPECT(tb_text_equal(lyrics[1].name, TB_TEXT("verse")));
    TB_TEST_EXPECT(tb_text_equal(lyrics[1].times, TB_TEXT("2")));
    TB_TEST_EXPECT_UINT(lyrics[0].times.length, ==, 0);
    tb_arena_destroy(arena);
}

TB_TEST(musicxml_signs, a_part_may_have_none)
{
    tb_arena *const arena = tb_arena_create(0);
    const tb_musicxml_score *const score = read_score(NOTE(""), arena);
    size_t count = 7;
    TB_TEST_EXPECT_POINTER(tb_musicxml_signs(score, 0, &count), ==, NULL);
    TB_TEST_EXPECT_UINT(count, ==, 0);
    count = 7;
    TB_TEST_EXPECT_POINTER(tb_musicxml_lyrics(score, 0, &count), ==, NULL);
    TB_TEST_EXPECT_UINT(count, ==, 0);
    tb_arena_destroy(arena);
}
