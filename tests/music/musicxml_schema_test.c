/* MusicXML against its schema: scores of each kind and version, what each
 * fault says and where, what every sort of value may be, and hostile scores:
 * random damage, and an allocator that fails at every allocation. */
#include "badger/arena.h"
#include "badger/fmt.h"
#include "badger/musicxml.h"
#include "badger/str.h"
#include "badger/test.h"

#include "test_allocator.h"

#include <string.h>

#define TEXT_CAPACITY ((size_t)8192)

/* Two measures of two parts: a chord, a tie, a chord symbol and words. */
static const char partwise[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<!DOCTYPE score-partwise PUBLIC \"-//Recordare//DTD MusicXML 4.0 Partwise//EN\"\n"
    "  \"http://www.musicxml.org/dtds/partwise.dtd\">\n"
    "<score-partwise version=\"4.0\" xmlns:xlink=\"http://www.w3.org/1999/xlink\">\n"
    "  <work><work-title>Study</work-title></work>\n"
    "  <credit><link xlink:href=\"https://example.com/\"/>\n"
    "    <credit-words xml:lang=\"en\" color=\"#800080\">Study</credit-words></credit>\n"
    "  <part-list>\n"
    "    <score-part id=\"P1\"><part-name>Lead</part-name></score-part>\n"
    "    <score-part id=\"P2\"><part-name>Bass</part-name></score-part>\n"
    "  </part-list>\n"
    "  <part id=\"P1\">\n"
    "    <measure number=\"1\">\n"
    "      <attributes><divisions>2</divisions><key><fifths>-3</fifths></key>\n"
    "        <time><beats>4</beats><beat-type>4</beat-type></time>\n"
    "        <clef><sign>G</sign><line>2</line></clef></attributes>\n"
    "      <harmony><root><root-step>C</root-step></root><kind>minor-seventh</kind></harmony>\n"
    "      <note><pitch><step>C</step><octave>4</octave></pitch><duration>8</duration>\n"
    "        <tie type=\"start\"/><voice>1</voice><type>whole</type>\n"
    "        <notations><tied type=\"start\"/></notations></note>\n"
    "      <note><chord/><pitch><step>E</step><alter>-1</alter><octave>4</octave></pitch>\n"
    "        <duration>8</duration></note>\n"
    "    </measure>\n"
    "    <measure number=\"2\">\n"
    "      <note><pitch><step>C</step><octave>4</octave></pitch><duration>8</duration>\n"
    "        <tie type=\"stop\"/></note>\n"
    "    </measure>\n"
    "  </part>\n"
    "  <part id=\"P2\">\n"
    "    <measure number=\"1\"><note><rest/><duration>8</duration></note></measure>\n"
    "    <measure number=\"2\"/>\n"
    "  </part>\n"
    "</score-partwise>\n";

static const char timewise[] =
    "<score-timewise version=\"3.1\"><part-list><score-part id=\"P1\"><part-name/></score-part>"
    "</part-list><measure number=\"1\"><part id=\"P1\"><note><rest/><duration>4</duration></note>"
    "</part></measure></score-timewise>";

/* Parse a text and validate it. Its errors keep nothing of the document. */
static tb_musicxml_result validate(tb_text text, tb_musicxml_error *error)
{
    tb_arena *const arena = tb_arena_create(0);
    const tb_xml_document *document = NULL;
    tb_musicxml_result result = TB_MUSICXML_OK;
    TB_TEST_REQUIRE_UINT(tb_xml_parse(text.bytes, text.length, NULL, arena, &document, NULL), ==,
                         TB_XML_OK);
    result = tb_musicxml_validate(document, NULL, error);
    TB_TEST_EXPECT_UINT(error->result, ==, result);
    tb_arena_destroy(arena);
    return result;
}

/* Validate the score above with the one place `from` is at made into `to`. */
static tb_musicxml_result validate_changed(const char *from, const char *to,
                                           tb_musicxml_error *error)
{
    const tb_text old = tb_text_from_cstr(from);
    const tb_text all = TB_TEXT(partwise);
    const size_t at = tb_text_find(all, 0, TB_TEXT_END, old);
    char changed[TEXT_CAPACITY] = {0};
    size_t length = 0;
    TB_TEST_REQUIRE_UINT(at, !=, TB_TEXT_NOT_FOUND);
    length = tb_fmt_buffer(changed, sizeof(changed), "%.*s%s%s", (int)at, all.bytes, to,
                           all.bytes + at + old.length);
    TB_TEST_REQUIRE_UINT(length, <, sizeof(changed));
    return validate(tb_text_make(changed, length), error);
}

/* A change to the score above, and what is then said of it. */
typedef struct fault_case
{
    const char *from;
    const char *to;
    tb_musicxml_fault fault;
    size_t line;
    const char *element;
    const char *attribute;
    const char *value;
    const char *part;
    const char *measure;
    const char *expected; /* What the error's own text begins with. */
} fault_case;

TB_TEST(musicxml_schema, accepts_scores_by_part_and_by_measure)
{
    tb_musicxml_error error = TB_ZERO;
    TB_TEST_EXPECT_UINT(validate(TB_TEXT(partwise), &error), ==, TB_MUSICXML_OK);
    TB_TEST_EXPECT_STRING(error.reason, ==, "");
    TB_TEST_EXPECT_UINT(error.fault, ==, TB_MUSICXML_FAULT_NONE);
    TB_TEST_EXPECT_UINT(validate(TB_TEXT(timewise), &error), ==, TB_MUSICXML_OK);
}

TB_TEST(musicxml_schema, accepts_every_version_up_to_4_0_and_knows_no_other)
{
    static const char *const known[] = {"1.0", "1.1", "2.0", "3.0", "3.1", " 4.0 "};
    static const char *const unknown[] = {"4.1", "5.0", "4", "", "four"};
    tb_musicxml_error error = TB_ZERO;
    char attribute[64] = {0};
    for (size_t index = 0; index < TB_TEST_COUNT_OF(known); index++)
    {
        (void)tb_fmt_buffer(attribute, sizeof(attribute), "<score-partwise version=\"%s\"",
                            known[index]);
        TB_TEST_CONTEXT("version \"%s\"", known[index]);
        TB_TEST_EXPECT_UINT(validate_changed("<score-partwise version=\"4.0\"", attribute, &error),
                            ==, TB_MUSICXML_OK);
    }
    for (size_t index = 0; index < TB_TEST_COUNT_OF(unknown); index++)
    {
        (void)tb_fmt_buffer(attribute, sizeof(attribute), "<score-partwise version=\"%s\"",
                            unknown[index]);
        TB_TEST_CONTEXT("version \"%s\"", unknown[index]);
        TB_TEST_EXPECT_UINT(validate_changed("<score-partwise version=\"4.0\"", attribute, &error),
                            ==, TB_MUSICXML_UNSUPPORTED);
        TB_TEST_EXPECT_UINT(error.fault, ==, TB_MUSICXML_FAULT_VERSION);
        TB_TEST_EXPECT_STRING(error.value, ==, unknown[index]);
    }
    /* A score that gives none is of version 1.0. */
    TB_TEST_EXPECT_UINT(validate_changed(" version=\"4.0\"", "", &error), ==, TB_MUSICXML_OK);
}

/* Each fault names the element, where it is, and what would have been right. */
TB_TEST(musicxml_schema, says_what_is_wrong_and_where)
{
    static const fault_case cases[] = {
        {"<chord/>", "<chords/>", TB_MUSICXML_FAULT_UNKNOWN_ELEMENT, 21, "chords", "", "", "P1",
         "1", "`chord`, `cue`, `grace`, `pitch`, `rest`, `unpitched`"},
        {"<rest/><duration>8</duration>", "<duration>8</duration><rest/>",
         TB_MUSICXML_FAULT_UNEXPECTED_ELEMENT, 30, "duration", "", "", "P2", "1", "`chord`"},
        {"<divisions>2</divisions>", "<divisions>2</divisions><divisions>2</divisions>",
         TB_MUSICXML_FAULT_UNEXPECTED_ELEMENT, 14, "divisions", "", "", "P1", "1", "`clef`"},
        {"<line>2</line>", "<line>2</line><line>2</line>", TB_MUSICXML_FAULT_UNEXPECTED_ELEMENT, 16,
         "line", "", "", "P1", "1", "`clef-octave-change`"},
        {"<octave>4</octave>", "", TB_MUSICXML_FAULT_MISSING_ELEMENT, 18, "pitch", "", "", "P1",
         "1", "`alter`, `octave`"},
        {"<step>C</step>", "<step>H</step>", TB_MUSICXML_FAULT_VALUE, 18, "step", "", "H", "P1",
         "1", "`A`, `B`, `C`, `D`, `E`, `F`, `G`"},
        {"<octave>4</octave>", "<octave>10</octave>", TB_MUSICXML_FAULT_VALUE, 18, "octave", "",
         "10", "P1", "1", "a whole number from 0 to 9"},
        {"<duration>8</duration>", "<duration>0</duration>", TB_MUSICXML_FAULT_VALUE, 18,
         "duration", "", "0", "P1", "1", "a number above 0"},
        {"<fifths>-3</fifths>", "<fifths><a/></fifths>", TB_MUSICXML_FAULT_UNKNOWN_ELEMENT, 14, "a",
         "", "", "P1", "1", "a whole number"},
        {"<fifths>-3</fifths>", "<fifths><step/></fifths>", TB_MUSICXML_FAULT_UNEXPECTED_ELEMENT,
         14, "step", "", "", "P1", "1", "a whole number"},
        {"<measure number=\"2\"/>", "<measure number=\"2\">tacet</measure>",
         TB_MUSICXML_FAULT_UNEXPECTED_TEXT, 31, "measure", "", "tacet", "P2", "2", "`attributes`"},
        {"<chord/>", "<chord> </chord>", TB_MUSICXML_FAULT_UNEXPECTED_TEXT, 21, "chord", "", " ",
         "P1", "1", "nothing more"},
        {"<tie type=\"start\"/>", "<tie type=\"begin\"/>", TB_MUSICXML_FAULT_VALUE, 19, "tie",
         "type", "begin", "P1", "1", "`start`, `stop`"},
        {"<tie type=\"start\"/>", "<tie/>", TB_MUSICXML_FAULT_MISSING_ATTRIBUTE, 19, "tie", "type",
         "", "P1", "1", "`start`, `stop`"},
        {"<tie type=\"start\"/>", "<tie type=\"start\" size=\"1\"/>",
         TB_MUSICXML_FAULT_UNKNOWN_ATTRIBUTE, 19, "tie", "size", "1", "P1", "1", ""},
        {"<score-part id=\"P2\">", "<score-part id=\"P1\">", TB_MUSICXML_FAULT_DUPLICATE_ID, 10,
         "score-part", "id", "P1", "", "", ""},
        {"<part id=\"P2\">", "<part id=\"P3\">", TB_MUSICXML_FAULT_UNKNOWN_ID, 29, "part", "id",
         "P3", "P3", "", ""},
        {"<part id=\"P2\">", "<part id=\"2\">", TB_MUSICXML_FAULT_VALUE, 29, "part", "id", "2", "2",
         "", "the name of another element"},
        {"xmlns:xlink=\"http://www.w3.org/1999/xlink\"", "", TB_MUSICXML_FAULT_NAMESPACE, 6, "link",
         "xlink:href", "https://example.com/", "", "", ""},
        {"xmlns:xlink=", "xmlns=", TB_MUSICXML_FAULT_NAMESPACE, 4, "score-partwise", "xmlns",
         "http://www.w3.org/1999/xlink", "", "", ""},
    };
    for (size_t index = 0; index < TB_TEST_COUNT_OF(cases); index++)
    {
        const fault_case *const row = &cases[index];
        tb_musicxml_error error = TB_ZERO;
        TB_TEST_CONTEXT("%s made %s", row->from, row->to);
        TB_TEST_EXPECT_UINT(validate_changed(row->from, row->to, &error), ==, TB_MUSICXML_INVALID);
        TB_TEST_EXPECT_STRING(tb_musicxml_fault_name(error.fault), ==,
                              tb_musicxml_fault_name(row->fault));
        TB_TEST_EXPECT_UINT(error.line, ==, row->line);
        TB_TEST_EXPECT_STRING(error.element, ==, row->element);
        TB_TEST_EXPECT_STRING(error.attribute, ==, row->attribute);
        TB_TEST_EXPECT_STRING(error.value, ==, row->value);
        TB_TEST_EXPECT_STRING(error.part, ==, row->part);
        TB_TEST_EXPECT_STRING(error.measure, ==, row->measure);
        TB_TEST_EXPECT(error.reason[0] != '\0');
        TB_TEST_CONTEXT("expected \"%s\", not \"%s\"", error.expected, row->expected);
        TB_TEST_EXPECT(tb_text_starts_with(tb_text_from_cstr(error.expected),
                                           tb_text_from_cstr(row->expected)));
        TB_TEST_EXPECT((row->expected[0] == '\0') == (error.expected[0] == '\0'));
    }
}

/* The place is the element's own, to the byte. */
TB_TEST(musicxml_schema, points_at_the_element)
{
    tb_musicxml_error error = TB_ZERO;
    const size_t at = tb_text_find(TB_TEXT(partwise), 0, TB_TEXT_END, TB_TEXT("<fifths>"));
    TB_TEST_EXPECT_UINT(validate_changed("<fifths>-3<", "<fifths>flat<", &error), ==,
                        TB_MUSICXML_INVALID);
    TB_TEST_EXPECT_UINT(error.offset, ==, at);
    TB_TEST_EXPECT_UINT(error.line, ==, 14);
    TB_TEST_EXPECT_UINT(error.column, ==, 48);
}

/* What may be right and is not supported is never called invalid. */
TB_TEST(musicxml_schema, keeps_unsupported_apart_from_invalid)
{
    tb_musicxml_error error = TB_ZERO;
    TB_TEST_EXPECT_UINT(validate(TB_TEXT("<opus version=\"4.0\"/>"), &error), ==,
                        TB_MUSICXML_UNSUPPORTED);
    TB_TEST_EXPECT_UINT(error.fault, ==, TB_MUSICXML_FAULT_ROOT);
    TB_TEST_EXPECT_UINT(validate(TB_TEXT("<song/>"), &error), ==, TB_MUSICXML_INVALID);
    TB_TEST_EXPECT_UINT(error.fault, ==, TB_MUSICXML_FAULT_ROOT);
    TB_TEST_EXPECT_UINT(
        validate_changed("<chord/>",
                         "<chord xmlns:x=\"http://www.w3.org/1999/xlink\" x:href=\"a\"/>", &error),
        ==, TB_MUSICXML_UNSUPPORTED);
    TB_TEST_EXPECT_UINT(error.fault, ==, TB_MUSICXML_FAULT_NAMESPACE);
    TB_TEST_EXPECT_UINT(
        validate_changed(
            "<chord/>",
            "<chord xmlns:i=\"http://www.w3.org/2001/XMLSchema-instance\" i:nil=\"true\"/>",
            &error),
        ==, TB_MUSICXML_UNSUPPORTED);
    TB_TEST_EXPECT_UINT(error.fault, ==, TB_MUSICXML_FAULT_INSTANCE_TYPE);
}

/* Where a program says its schema is may be on any element, and is not read. */
TB_TEST(musicxml_schema, lets_a_score_name_its_schema)
{
    tb_musicxml_error error = TB_ZERO;
    TB_TEST_EXPECT_UINT(
        validate_changed("xmlns:xlink=",
                         "xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\" xmlns=\"\" "
                         "xsi:noNamespaceSchemaLocation=\"musicxml.xsd\" xmlns:xlink=",
                         &error),
        ==, TB_MUSICXML_OK);
    /* The prefix must be declared as that namespace's. */
    TB_TEST_EXPECT_UINT(
        validate_changed("xmlns:xlink=", "xsi:schemaLocation=\"a\" xmlns:xlink=", &error), ==,
        TB_MUSICXML_INVALID);
    TB_TEST_EXPECT_UINT(error.fault, ==, TB_MUSICXML_FAULT_UNKNOWN_ATTRIBUTE);
}

/* An attribute's value, on the element of the score above that has it. */
typedef struct value_case
{
    const char *element; /* As in the score. */
    const char *attribute;
    const char *right[6];
    const char *wrong[10];
} value_case;

static void expect_value(const value_case *row, const char *value, bool is_right)
{
    tb_musicxml_error error = TB_ZERO;
    char changed[256] = {0};
    (void)tb_fmt_buffer(changed, sizeof(changed), "%s %s=\"%s\"", row->element, row->attribute,
                        value);
    TB_TEST_CONTEXT("%s=\"%s\"", row->attribute, value);
    (void)validate_changed(row->element, changed, &error);
    TB_TEST_EXPECT_UINT(error.fault, ==,
                        is_right ? TB_MUSICXML_FAULT_NONE : TB_MUSICXML_FAULT_VALUE);
    TB_TEST_EXPECT((error.expected[0] == '\0') == is_right);
}

TB_TEST(musicxml_schema, knows_every_sort_of_value)
{
    static const value_case rows[] = {
        {"<note",
         "default-x",
         {"1", "-1.5", "+.5", "5.", " 7 ", "99999999999999999999"},
         {"", ".", "-", "1e3", "1,5", "0x1", "1 2"}},
        {"<note", "dynamics", {"0", "0.0", "-0", "90.5"}, {"-1", "-0.1", "loud"}},
        {"<note",
         "color",
         {"#800080", "#40800080"},
         {"#aabbcc", "#FFF", "800080", "#8000800", "#80008G", "red", ""}},
        {"<note",
         "time-only",
         {"1", "1,2", "1, 2, 10"},
         {"", "0", "01", "1,", ",1", "1 2", "1,,2"}},
        {"<note", "print-object", {"yes", "no", " yes "}, {"Yes", "", "y e s"}},
        {"<note", "font-family", {"Arial", "Arial, serif"}, {"", ",", "Arial,", "a,,b"}},
        {"<note", "font-size", {"12", "12.5", "xx-small"}, {"tiny", ""}},
        {"<note", "id", {"n1", "_n", "n.1-2", "\xC3\xA9t"}, {"1n", "a:b", "a b", "", "-n"}},
        {"<credit-words", "letter-spacing", {"normal", "1.5"}, {"wide"}},
        {"<credit-words", "rotation", {"-180", "180", "0.5"}, {"-180.1", "181", "180.01"}},
        {"<credit-words", "underline", {"0", "3"}, {"4", "-1", "1.0"}},
        {"<clef", "number", {"1", "2"}, {"0", "-1", "1.0", "one"}},
        {"<measure number=\"1\"", "text", {"1", "1a"}, {"", "  "}},
        {"<tied type=\"start\"", "number", {"1", "16"}, {"0", "17", "99999999999"}},
        {"<link", "xlink:show", {"new", "none"}, {"old", ""}},
    };
    for (size_t index = 0; index < TB_TEST_COUNT_OF(rows); index++)
    {
        for (size_t at = 0; at < TB_TEST_COUNT_OF(rows[index].right); at++)
        {
            if (rows[index].right[at] != NULL)
            {
                expect_value(&rows[index], rows[index].right[at], true);
            }
        }
        for (size_t at = 0; at < TB_TEST_COUNT_OF(rows[index].wrong); at++)
        {
            if (rows[index].wrong[at] != NULL)
            {
                expect_value(&rows[index], rows[index].wrong[at], false);
            }
        }
    }
}

/* The same for the values elements hold, each beside one the score above has. */
typedef struct text_case
{
    const char *from;
    const char *format; /* With one %s, for the value. */
    const char *right[6];
    const char *wrong[14];
} text_case;

TB_TEST(musicxml_schema, knows_the_values_of_elements)
{
    static const text_case rows[] = {
        {"<credit>",
         "<identification><encoding><encoding-date>%s</encoding-date></encoding></identification>"
         "<credit>",
         {"2027-01-31", "2024-02-29", "2000-02-29", "12024-02-29", "-2024-02-29"},
         {"2023-02-29", "1900-02-29", "2024-04-31", "2024-13-01", "2024-00-01", "2024-01-00",
          "2024-1-1", "24-01-01", "0000-01-01", "02024-01-01", "2024-01-01Z", "2024/01/01", "",
          "2024-01-01T00:00"}},
        {"<kind>minor-seventh</kind>",
         "<kind>%s</kind>",
         {"dominant-13th", "none", "major"},
         {"m7", "", "Major", " major "}},
        {"<beats>4</beats>", "<beats>%s</beats>", {"3+2", "", "4"}, {NULL}},
        {"<part-name>Lead</part-name>", "<part-name>%s</part-name>", {"", " a  b "}, {NULL}},
        {"</pitch><duration>8</duration>\n        <tie type=\"start\"/><voice>1</voice>"
         "<type>whole</type>",
         "</pitch><duration>8</duration><voice>1</voice><type>whole</type>"
         "<accidental smufl=\"%s\">sharp</accidental>",
         {"accidentalSharp", "medRenFlatSoftB", "medRenNatura1", "medRenSharpCroix",
          "kievanAccidentalSharp"},
         {"acc", "sharp", "", "medRenFla", "acc idental"}},
        {"</pitch><duration>8</duration>\n        <tie type=\"start\"/><voice>1</voice>"
         "<type>whole</type>\n        <notations>",
         "</pitch><duration>8</duration><voice>1</voice><notations><ornaments><trill-mark/>"
         "<wavy-line type=\"start\" smufl=\"%s\"/></ornaments>",
         {"wiggleTrill", "guitarVibratoStroke", "guitarWideVibratoStroke"},
         {"wiggle", "guitarVibrato", "trill", "guitarVibratoStrokes"}},
        {"<measure number=\"2\"/>",
         "<measure number=\"2\"><barline><ending number=\"%s\" "
         "type=\"start\"/></barline></measure>",
         {"1", "1, 2", "1,2,3", "", "  "},
         {"one", "0", "1;2", "1 2"}},
        {"<measure number=\"2\"/>",
         "<measure number=\"2\"><barline><segno smufl=\"%s\"/></barline></measure>",
         {"segno", "segnoSerpent1"},
         {"coda", "Segno", ""}},
        {"<measure number=\"2\"/>",
         "<measure number=\"2\"><barline><coda smufl=\"%s\"/></barline></measure>",
         {"coda", "codaSquare"},
         {"segno", "xcoda"}},
        {"<credit-words xml:lang=\"en\"",
         "<credit-words xml:lang=\"%s\"",
         {"en", "de-CH-1996", "", "x-klingon"},
         {"e1", "en-", "-en", "abcdefghi", "en us", "en-abcdefghi"}},
    };
    for (size_t index = 0; index < TB_TEST_COUNT_OF(rows); index++)
    {
        const text_case *const row = &rows[index];
        const size_t right_count = TB_TEST_COUNT_OF(row->right);
        for (size_t at = 0; at < right_count + TB_TEST_COUNT_OF(row->wrong); at++)
        {
            const bool is_right = at < right_count;
            const char *const value = is_right ? row->right[at] : row->wrong[at - right_count];
            tb_musicxml_error error = TB_ZERO;
            char changed[512] = {0};
            if (value == NULL)
            {
                continue;
            }
            (void)tb_fmt_buffer(changed, sizeof(changed), row->format, value);
            (void)validate_changed(row->from, changed, &error);
            TB_TEST_CONTEXT("%s", changed);
            TB_TEST_EXPECT_STRING(tb_musicxml_fault_name(error.fault), ==,
                                  is_right ? "none" : "value");
        }
    }
}

/* A list too long for the error says that there is more. */
TB_TEST(musicxml_schema, cuts_what_does_not_fit)
{
    tb_musicxml_error error = TB_ZERO;
    char longer[256] = {0};
    TB_TEST_EXPECT_UINT(validate_changed("<kind>minor-seventh</kind>", "<kind>m7</kind>", &error),
                        ==, TB_MUSICXML_INVALID);
    TB_TEST_EXPECT(tb_text_ends_with(tb_text_from_cstr(error.expected), TB_TEXT("`, ...")));
    /* 62 bytes and a character of two, of which 63 bytes would hold half. */
    memset(longer, 'x', 62);
    (void)tb_fmt_buffer(longer + 62, sizeof(longer) - 62, "\xC3\xA9</step>");
    {
        char changed[300] = {0};
        (void)tb_fmt_buffer(changed, sizeof(changed), "<step>%s", longer);
        TB_TEST_EXPECT_UINT(validate_changed("<step>C</step>", changed, &error), ==,
                            TB_MUSICXML_INVALID);
    }
    TB_TEST_EXPECT_UINT(tb_str_length(error.value), ==, 62);
}

/* What was kept beside the elements changes nothing, but for a value it divides. */
TB_TEST(musicxml_schema, reads_documents_that_keep_comments_and_space)
{
    static const char divided[] =
        "<score-partwise><part-list><score-part id=\"P1\"><part-name>a<!-- "
        "b -->c</part-name></score-part></part-list><part id=\"P1\">"
        "<measure number=\"1\"/></part></score-partwise>";
    tb_arena *const arena = tb_arena_create(0);
    const tb_xml_document *document = NULL;
    tb_xml_options options = TB_ZERO;
    tb_musicxml_error error = TB_ZERO;
    options.flags = TB_XML_KEEP_COMMENTS | TB_XML_KEEP_SPACE;
    TB_TEST_REQUIRE_UINT(
        tb_xml_parse(partwise, sizeof(partwise) - 1, &options, arena, &document, NULL), ==,
        TB_XML_OK);
    TB_TEST_EXPECT_UINT(tb_musicxml_validate(document, NULL, NULL), ==, TB_MUSICXML_OK);
    TB_TEST_REQUIRE_UINT(
        tb_xml_parse(divided, sizeof(divided) - 1, &options, arena, &document, NULL), ==,
        TB_XML_OK);
    TB_TEST_EXPECT_UINT(tb_musicxml_validate(document, NULL, &error), ==, TB_MUSICXML_UNSUPPORTED);
    TB_TEST_EXPECT_UINT(error.fault, ==, TB_MUSICXML_FAULT_DIVIDED_VALUE);
    tb_arena_destroy(arena);
}

/* Random damage, which must be answered and never followed out of bounds. */
TB_TEST(musicxml_schema, survives_damaged_scores)
{
    static const char *const pieces[] = {
        "note", "<note>",           "</note>", "<chord/>", "id=\"P1\"", "P1",      " ",       "0",
        "\"",   "<part id=\"P1\">", "xmlns",   "",         "type",      "<rest/>", "</pitch>"};
    tb_arena *const arena = tb_arena_create(0);
    size_t parsed = 0;
    for (size_t round = 0; round < 3000; round++)
    {
        char damaged[TEXT_CAPACITY] = {0};
        const tb_xml_document *document = NULL;
        const size_t length = sizeof(partwise) - 1;
        const size_t at = (size_t)tb_test_random_below(length);
        const size_t lost = (size_t)tb_test_random_below(tb_test_random_below(4) == 0 ? 200 : 12);
        const size_t after = at + lost < length ? at + lost : length;
        const char *const piece = pieces[tb_test_random_below(TB_TEST_COUNT_OF(pieces))];
        const size_t size = tb_fmt_buffer(damaged, sizeof(damaged), "%.*s%s%s", (int)at, partwise,
                                          piece, partwise + after);
        tb_arena_reset(arena);
        if (tb_xml_parse(damaged, size, NULL, arena, &document, NULL) == TB_XML_OK)
        {
            tb_musicxml_error error = TB_ZERO;
            const tb_musicxml_result result = tb_musicxml_validate(document, NULL, &error);
            TB_TEST_EXPECT((result == TB_MUSICXML_OK) == (error.fault == TB_MUSICXML_FAULT_NONE));
            TB_TEST_EXPECT(result == TB_MUSICXML_OK || error.line > 0);
            parsed++;
        }
    }
    TB_TEST_EXPECT_UINT(parsed, >, 50);
    tb_arena_destroy(arena);
}

/* Enough IDs and references that room for them grows, with each allocation refused in turn. */
TB_TEST(musicxml_schema, reports_running_out_of_memory)
{
    tb_arena *const arena = tb_arena_create(0);
    const tb_xml_document *document = NULL;
    tb_test_allocator tracker = TB_ZERO;
    tb_allocator allocator = TB_ZERO;
    tb_musicxml_result result = TB_MUSICXML_NO_MEMORY;
    size_t successes = 0;
    char text[TEXT_CAPACITY * 2] = {0};
    size_t length = tb_fmt_buffer(text, sizeof(text), "<score-partwise><part-list>");
    for (size_t part = 0; part < 100; part++)
    {
        length += tb_fmt_buffer(text + length, sizeof(text) - length,
                                "<score-part id=\"P%zu\"><part-name/></score-part>", part);
    }
    length += tb_fmt_buffer(text + length, sizeof(text) - length, "</part-list>");
    for (size_t part = 0; part < 100; part++)
    {
        length += tb_fmt_buffer(text + length, sizeof(text) - length,
                                "<part id=\"P%zu\"><measure number=\"1\"/></part>", 99 - part);
    }
    length += tb_fmt_buffer(text + length, sizeof(text) - length, "</score-partwise>");
    TB_TEST_REQUIRE_UINT(length, <, sizeof(text));
    TB_TEST_REQUIRE_UINT(tb_xml_parse(text, length, NULL, arena, &document, NULL), ==, TB_XML_OK);
    allocator = tb_test_allocator_start(&tracker);
    for (; result == TB_MUSICXML_NO_MEMORY && successes < 100; successes++)
    {
        tb_musicxml_error error = TB_ZERO;
        tb_test_allocator_fail_after(&tracker, successes);
        result = tb_musicxml_validate(document, &allocator, &error);
        TB_TEST_EXPECT(result != TB_MUSICXML_NO_MEMORY || error.fault == TB_MUSICXML_FAULT_MEMORY);
        TB_TEST_EXPECT_UINT(tracker.live_block_count, ==, 0);
        TB_TEST_EXPECT_UINT(tracker.violation_count, ==, 0);
    }
    TB_TEST_EXPECT_UINT(result, ==, TB_MUSICXML_OK);
    /* Two lists, each of 64 and then of 128. */
    TB_TEST_EXPECT_UINT(successes, ==, 5);
    tb_arena_destroy(arena);
}

TB_TEST(musicxml_schema, names_its_faults)
{
    TB_TEST_EXPECT_STRING(tb_musicxml_fault_name(TB_MUSICXML_FAULT_NONE), ==, "none");
    TB_TEST_EXPECT_STRING(tb_musicxml_fault_name(TB_MUSICXML_FAULT_UNKNOWN_ELEMENT), ==,
                          "unknown-element");
    TB_TEST_EXPECT_STRING(tb_musicxml_fault_name(TB_MUSICXML_FAULT_INSTANCE_TYPE), ==,
                          "instance-type");
    TB_TEST_EXPECT_STRING(tb_musicxml_fault_name(TB_MUSICXML_FAULT_PART_LENGTH), ==, "part-length");
    TB_TEST_EXPECT_STRING(
        tb_musicxml_fault_name((tb_musicxml_fault)(TB_MUSICXML_FAULT_PART_LENGTH + 1)), ==,
        "unknown fault");
}
