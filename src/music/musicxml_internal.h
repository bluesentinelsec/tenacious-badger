/* What the parts of the MusicXML module share. */
#ifndef TB_MUSICXML_INTERNAL_H
#define TB_MUSICXML_INTERNAL_H

#include "musicxml_tables.h"

#include "badger/musicxml.h"
#include "badger/sort.h"

/* A text without the white space around it, as the schema reads every value but a string. */
tb_text tb_mx_trim(tb_text text);

/* Whether a text is a value of a kind, an index of tb_mx_values. */
bool tb_mx_is_value(tb_text text, size_t kind);

/* Write what a kind of value may be, as "a whole number from 1 to 16" or "`up`, `down`". */
void tb_mx_describe_value(size_t kind, char *output, size_t size);

/* Put a text in a buffer with a terminator, cut at a whole character when it is too long. */
void tb_mx_copy(char *output, size_t size, tb_text text);

/* Add a name to a list of them. false, with "..." added, when there is no more room. */
bool tb_mx_add_name(char *output, size_t size, tb_text name);

/* What is wrong with the score, at a node of it: everything of an error but what was expected,
 * which is left as it is. */
tb_musicxml_result tb_mx_fail_at(tb_musicxml_error *error, const tb_xml_document *document,
                                 tb_musicxml_result result, tb_musicxml_fault fault,
                                 tb_xml_node node, const char *reason);

/* What is wrong with a file before there is a score in it. */
tb_musicxml_result tb_mx_fail_file(tb_musicxml_error *error, tb_musicxml_result result,
                                   tb_musicxml_fault fault, const char *reason);

/* Read XML, and say what is wrong with it as an error of a score. */
tb_musicxml_result tb_mx_parse(const void *bytes, size_t length, size_t max_length, tb_arena *arena,
                               const tb_xml_document **document, tb_musicxml_error *error);

/* Whether a file begins as an archive does. */
bool tb_mx_is_archive(const void *bytes, size_t length);

/* Take the score's file out of an `.mxl`. Its bytes are the allocator's, `*length` of them. */
tb_musicxml_result tb_mx_unpack(const void *archive, size_t archive_length, size_t max_length,
                                const tb_allocator *allocator, unsigned char **bytes,
                                size_t *length, tb_musicxml_error *error);

/* Where a measure is in time, in quarter notes: the same in every part. */
typedef struct tb_mx_measure_time
{
    tb_fraction start;
    tb_fraction length;
} tb_mx_measure_time;

/* Changes of one kind in a part, in the order of time once the score is read: structures that each
 * begin with a tb_musicxml_place. */
typedef struct tb_mx_changes
{
    void *items;
    size_t count;
} tb_mx_changes;

/* The music of one part. */
typedef struct tb_mx_part
{
    tb_musicxml_part shown;
    tb_xml_node *measures; /* For each measure, the element with the part's music. */
    tb_musicxml_note *notes;
    size_t note_count;
    size_t *first_notes; /* For each measure, its first note; and then the count of notes. */
    tb_musicxml_instrument *instruments;
    size_t instrument_count;
    tb_mx_changes keys;           /* Of tb_musicxml_key. */
    tb_mx_changes times;          /* Of tb_musicxml_time. */
    tb_mx_changes clefs;          /* Of tb_musicxml_clef. */
    tb_mx_changes transpositions; /* Of tb_musicxml_transposition. */
    tb_mx_changes chords;         /* Of tb_musicxml_chord. */
    tb_mx_changes marks;          /* Of tb_musicxml_mark. */
    tb_musicxml_degree *degrees;  /* Of all the chords, one after another. */
    size_t degree_count;
    tb_musicxml_tone *tones; /* The same. */
    tb_musicxml_diagram *diagrams;
    size_t diagram_count;
    tb_musicxml_diagram_note *diagram_notes; /* The same. */
    size_t diagram_note_count;
    size_t tone_count;
    tb_musicxml_span *slurs;
    size_t slur_count; /* Until they are found, how many ends of one the notes have. */
    tb_musicxml_span *tuplets;
    size_t tuplet_count; /* The same. */
    tb_musicxml_sign *signs;
    size_t sign_count; /* Until they are read, how many there are to read. */
    tb_musicxml_lyric *lyrics;
    size_t lyric_count; /* The same. */
} tb_mx_part;

struct tb_musicxml_score
{
    const tb_xml_document *document;
    tb_musicxml_info info;
    tb_mx_part *parts;
    size_t *by_id; /* The parts' positions, in the order of their IDs. */
    size_t part_count;
    tb_musicxml_group *groups;
    size_t group_count;
    size_t measure_count;
    tb_mx_measure_time *times; /* Of each measure. */
    /* For each node, which of tb_mx_elements it is. NULL but while the score is read. */
    const uint16_t *elements;
};

/* An attribute's value without the white space around it; empty when there is none. */
tb_text tb_mx_attribute_of(const tb_xml_document *document, tb_xml_node node, tb_text name);

/* The text of the first element of a name in a node, without the white space around it. */
tb_text tb_mx_child_text(const tb_xml_document *document, tb_xml_node node, tb_text name);

/* Hold a score to the schema, as tb_musicxml_validate() does, and write which of tb_mx_elements
 * each element under the root is, at its node. `elements` has room for the nodes and one more, or
 * is NULL. */
tb_musicxml_result tb_mx_check(const tb_xml_document *document, const tb_allocator *allocator,
                               uint16_t *elements, tb_musicxml_error *error);

/* Say that there is no more memory. */
tb_musicxml_result tb_mx_fail_memory_of(tb_musicxml_error *error);

/* What a measure is read with. */
typedef struct tb_mx_cursor
{
    const tb_xml_document *document;
    const uint16_t *elements; /* The score's. */
    tb_musicxml_error *error;
    tb_fraction quarter; /* How long one division is. It lasts from measure to measure. */
    tb_fraction now;     /* From the start of the measure. */
    tb_fraction reached; /* The furthest that anything in the measure goes. */
    const tb_musicxml_note *before; /* What a chord's next note joins, or NULL. */
} tb_mx_cursor;

/* Say what is wrong with a value. */
tb_musicxml_result tb_mx_fail_value(const tb_mx_cursor *cursor, tb_musicxml_result result,
                                    tb_musicxml_fault fault, tb_xml_node node, tb_text value,
                                    const char *reason);

/* Say that a number is beyond what can be held. */
tb_musicxml_result tb_mx_fail_range(const tb_mx_cursor *cursor, tb_xml_node node, tb_text value);

/* Read the number in an element, which the schema found to be one. */
tb_musicxml_result tb_mx_read_exact(const tb_mx_cursor *cursor, tb_xml_node node,
                                    tb_fraction *number);

/* Read the whole number in an element, which the schema found to be zero or above. */
tb_musicxml_result tb_mx_read_count(const tb_mx_cursor *cursor, tb_xml_node node, uint32_t *count);

/* Read the integer in an element, which the schema found to be one. Without an element it stays. */
tb_musicxml_result tb_mx_read_integer(const tb_mx_cursor *cursor, tb_xml_node node,
                                      int32_t *integer);

/* Read the number of a staff. */
tb_musicxml_result tb_mx_read_staff(const tb_mx_cursor *cursor, tb_xml_node node, uint32_t *staff);

/* Read the instruments that the part list gives a part. */
tb_musicxml_result tb_mx_read_instruments(const tb_xml_document *document, tb_mx_part *part,
                                          tb_arena *arena, tb_musicxml_error *error);

/* Read which instrument a note says it is for. */
tb_musicxml_result tb_mx_read_instrument_of(const tb_mx_cursor *cursor, const tb_mx_part *part,
                                            tb_xml_node node, tb_musicxml_note *note);

/* Make room for changes of one kind. false when there is no more memory. */
bool tb_mx_make_changes(tb_mx_changes *changes, size_t count, size_t size, size_t alignment,
                        tb_arena *arena);

/* Move changes from the time of their measures to the score's, and sort them: by `compare`, or by
 * time and the order of the file when it is NULL. false when that is beyond what can be held. */
bool tb_mx_place_changes(const tb_musicxml_score *score, tb_mx_changes *changes, size_t size,
                         tb_sort_compare_function *compare);

/* Which note type a name is; none for a name that is none. */
tb_musicxml_note_type tb_mx_type_of(tb_text name);

/* The name of a note type; empty for none. */
tb_text tb_mx_type_name(tb_musicxml_note_type type);

/* How much of each thing the music of a part has. */
typedef struct tb_mx_counts
{
    size_t notes;
    size_t keys;
    size_t times;
    size_t clefs;
    size_t transpositions;
    size_t chords;
    size_t degrees;
    size_t diagrams;
    size_t diagram_notes;
} tb_mx_counts;

/* Count the marks in an element of a measure, in the part's own count of them. */
void tb_mx_count_marks(const tb_musicxml_score *score, tb_mx_part *part, tb_xml_node node);

/* Make room for the marks of a part that are counted. false when there is no more memory. */
bool tb_mx_make_marks(tb_mx_part *part, tb_arena *arena);

/* Read the marks in an element of a measure, which has none when it is of another name. */
tb_musicxml_result tb_mx_read_marks(const tb_mx_cursor *cursor, tb_mx_part *part, tb_xml_node node,
                                    size_t measure);

/* Put the marks of a part in the time of the score. false when that is beyond what can be held. */
bool tb_mx_place_marks(const tb_musicxml_score *score, tb_mx_part *part);

/* Count what is in a `harmony` element. */
void tb_mx_count_harmony(const tb_musicxml_score *score, tb_xml_node node, tb_mx_counts *counts);

/* Make room for the chord symbols of a part. false when there is no more memory. */
bool tb_mx_make_chords(const tb_mx_counts *counts, tb_mx_part *part, tb_arena *arena);

/* Read a `harmony` element, with the chords of its stack. */
tb_musicxml_result tb_mx_read_harmony(const tb_mx_cursor *cursor, tb_mx_part *part,
                                      tb_xml_node node, size_t measure);

/* Put the chords of a part in the time of the score, and find how long each holds. false when that
 * is beyond what can be held. */
bool tb_mx_place_chords(const tb_musicxml_score *score, tb_mx_part *part);

/* Count what is in an `attributes` element. */
void tb_mx_count_attributes(const tb_musicxml_score *score, tb_xml_node node, tb_mx_counts *counts);

/* Make room for the changes of a part's attributes. false when there is no more memory. */
bool tb_mx_make_attributes(const tb_mx_counts *counts, tb_mx_part *part, tb_arena *arena);

/* Read an `attributes` element, each of its changes at the cursor. */
tb_musicxml_result tb_mx_read_attributes(tb_mx_cursor *cursor, tb_mx_part *part, tb_xml_node node,
                                         size_t measure);

/* Give each measure that no part has music in the length its time signature says. */
void tb_mx_fill_empty_measures(tb_musicxml_score *score);

/* Put the changes of a part in the time of the score, and in its order. false when that is beyond
 * what can be held. */
bool tb_mx_place_attributes(const tb_musicxml_score *score, tb_mx_part *part);

/* Find what each note of a part sounds as, once all are in the order of time. */
tb_musicxml_result tb_mx_sound_notes(const tb_musicxml_score *score, tb_mx_part *part,
                                     tb_musicxml_error *error);

/* Read what an element of a note, `tie` or `notations`, says of ties, and count the ends of slurs
 * and tuplets, and the signs, in it. */
void tb_mx_read_tie(const tb_xml_document *document, tb_xml_node node, tb_musicxml_note *note);
void tb_mx_read_notations(const tb_mx_cursor *cursor, tb_mx_part *part, tb_xml_node node,
                          tb_musicxml_note *note);

/* Read the groups of the parts that `part-list` has. false when there is no more memory. */
bool tb_mx_read_groups(tb_musicxml_score *score, tb_xml_node list, tb_arena *arena);

/* Which end of a line a `type` is: NONE for one that is no end. */
tb_musicxml_end tb_mx_end_of(tb_text type);

/* How many signs an element of `notations` is, or has; and how many lyrics a `lyric` has. */
size_t tb_mx_count_signs(const tb_mx_cursor *cursor, tb_xml_node node);
size_t tb_mx_count_lyrics(const tb_mx_cursor *cursor, tb_xml_node node);

/* Read the signs and the lyrics of a part, which are counted, once its notes are in the order of
 * time. false when there is no more memory. */
bool tb_mx_read_signs(const tb_musicxml_score *score, tb_mx_part *part, tb_arena *arena);

/* Find what each tie, slur and tuplet of a part joins, once its notes are in the order of time.
 * false when there is no more memory. */
bool tb_mx_join_notes(const tb_musicxml_score *score, tb_mx_part *part, tb_arena *arena);

/* Read the notes of every part, whose measures are found, and when each measure begins. */
tb_musicxml_result tb_mx_read_notes(tb_musicxml_score *score, tb_arena *arena,
                                    tb_musicxml_error *error);

#endif
