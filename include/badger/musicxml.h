/** @file musicxml.h
 * @brief MusicXML 4.0: scores read from files, strictly, and what is wrong
 * with one that is not what the format allows.
 *
 * MusicXML is how notation programs exchange scores. Two ways in:
 *
 * - **A score** (tb_musicxml_read()) takes the bytes of a `.musicxml`, `.xml`
 *   or `.mxl` file, and gives its parts, its measures, its notes in exact
 *   time, and what it says of itself. Nothing is lost: each has its element in the XML document
 * beneath.
 * - **A check** (tb_musicxml_validate(), the primitive the other stands on)
 *   holds a document that badger/xml.h parsed to the W3C's schema of version
 *   4.0: every element, its place and how often it comes, every attribute, and
 *   every value.
 *
 * @code
 * const tb_musicxml_score *score = NULL;
 * tb_musicxml_error error = TB_ZERO;
 *
 * if (tb_musicxml_read(bytes, length, NULL, arena, &score, &error) != TB_MUSICXML_OK)
 * {
 *     tb_fmt_print_error("%zu:%zu: %s: %s; expected %s\n", error.line, error.column,
 *                        error.element, error.reason, error.expected);
 * }
 * @endcode
 *
 * **Invalid is not unsupported.** A score the schema refuses is
 * TB_MUSICXML_INVALID. One that is or may be right and asks for what this
 * module lacks, as a later version of the format does, is
 * TB_MUSICXML_UNSUPPORTED, and the error names the feature.
 *
 * **Running out of memory is a result**, TB_MUSICXML_NO_MEMORY, and never ends
 * the process, but for what badger/zip.h takes to open an `.mxl` file.
 *
 * @par Threading
 * A score is immutable once read: its accessors are thread-safe, for as long
 * as its arena is neither reset nor destroyed. Every other function here is
 * thread-safe, and nothing is kept between calls.
 */
#ifndef TB_MUSICXML_H
#define TB_MUSICXML_H

#include "badger/allocator.h"
#include "badger/api.h"
#include "badger/arena.h"
#include "badger/fraction.h"
#include "badger/text.h"
#include "badger/xml.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief Whether a score can be used. */
typedef enum tb_musicxml_result
{
    TB_MUSICXML_OK,          /**< Success. */
    TB_MUSICXML_NO_MEMORY,   /**< The allocator gave no more memory. */
    TB_MUSICXML_INVALID,     /**< The document is not a MusicXML 4.0 score. */
    TB_MUSICXML_UNSUPPORTED, /**< It may be a right one, and asks for what is not supported here. */
    TB_MUSICXML_TOO_LARGE,   /**< It is longer, or nests deeper, than the limit. */
    TB_MUSICXML_OUTPUT_FAILED /**< The stream that it is written to refused it. */
} tb_musicxml_result;

/** @brief What is wrong: a code to act on, where tb_musicxml_error::reason is words to show. */
typedef enum tb_musicxml_fault
{
    TB_MUSICXML_FAULT_NONE,               /**< Nothing is. */
    TB_MUSICXML_FAULT_MEMORY,             /**< There was no more memory. */
    TB_MUSICXML_FAULT_ROOT,               /**< The root element is not a score's. */
    TB_MUSICXML_FAULT_VERSION,            /**< The score is of a version that is not known. */
    TB_MUSICXML_FAULT_NAMESPACE,          /**< A name is in a namespace it may not be in. */
    TB_MUSICXML_FAULT_UNKNOWN_ELEMENT,    /**< The format has no such element. */
    TB_MUSICXML_FAULT_UNEXPECTED_ELEMENT, /**< The element may not be there. */
    TB_MUSICXML_FAULT_MISSING_ELEMENT,    /**< An element ends before one it must hold. */
    TB_MUSICXML_FAULT_UNEXPECTED_TEXT,    /**< Text is where only elements may be. */
    TB_MUSICXML_FAULT_UNKNOWN_ATTRIBUTE,  /**< The element has no such attribute. */
    TB_MUSICXML_FAULT_MISSING_ATTRIBUTE,  /**< An attribute the element must have is not there. */
    TB_MUSICXML_FAULT_VALUE,              /**< A text or an attribute's value is not one allowed. */
    TB_MUSICXML_FAULT_DUPLICATE_ID,       /**< Two elements have one ID. */
    TB_MUSICXML_FAULT_UNKNOWN_ID,         /**< A reference is to an ID no element has. */
    TB_MUSICXML_FAULT_DIVIDED_VALUE,      /**< A comment that was kept divides a value. */
    TB_MUSICXML_FAULT_INSTANCE_TYPE,      /**< `xsi:type` or `xsi:nil` is used. */
    TB_MUSICXML_FAULT_ENCODING,           /**< The file is not text in an encoding that is read. */
    TB_MUSICXML_FAULT_MARKUP,             /**< The file is not XML, or XML of a kind not read. */
    TB_MUSICXML_FAULT_TRUNCATED,          /**< The file ends before the score does. */
    TB_MUSICXML_FAULT_LIMIT,              /**< The file is longer or nests deeper than the limit. */
    TB_MUSICXML_FAULT_ARCHIVE,            /**< The `.mxl` file is a damaged archive. */
    TB_MUSICXML_FAULT_CONTAINER,      /**< The `.mxl` file does not say which file is its score. */
    TB_MUSICXML_FAULT_PART_REFERENCE, /**< A part refers to what is no part of the part list. */
    TB_MUSICXML_FAULT_DUPLICATE_PART, /**< A part comes twice where it may come once. */
    TB_MUSICXML_FAULT_PART_LENGTH,    /**< Parts do not have the same measures. */
    TB_MUSICXML_FAULT_CHORD,          /**< A note joins a chord where there is none to join. */
    TB_MUSICXML_FAULT_POSITION,       /**< Time goes back to before the measure began. */
    TB_MUSICXML_FAULT_RANGE,          /**< A number is beyond what can be held. */
    TB_MUSICXML_FAULT_REPEAT,         /**< A repeat, an ending or a jump leads nowhere. */
    TB_MUSICXML_FAULT_INSTRUMENT_REFERENCE /**< A note is for no instrument of its part. */
} tb_musicxml_fault;

/** @brief Room for a name or a value in an error, with its terminator. */
#define TB_MUSICXML_ERROR_NAME_SIZE 64
/** @brief Room for what was expected in an error, with its terminator. */
#define TB_MUSICXML_ERROR_EXPECTED_SIZE 256

/**
 * @brief What is wrong with a score, and where.
 *
 * Every text ends in a NUL, is cut to fit at a whole character, and is "" when
 * the error has none.
 */
typedef struct tb_musicxml_error
{
    tb_musicxml_result result; /**< What the call returned. */
    tb_musicxml_fault fault;   /**< What is wrong. */
    size_t offset;             /**< Byte offset of the element in the text as UTF-8. */
    size_t line;               /**< Its line, from 1. */
    size_t column;             /**< The byte in the line, from 1. */
    const char *reason;        /**< A short phrase in lower case; static. */
    char element[TB_MUSICXML_ERROR_NAME_SIZE];      /**< The element that is wrong. */
    char attribute[TB_MUSICXML_ERROR_NAME_SIZE];    /**< The attribute that is. */
    char value[TB_MUSICXML_ERROR_NAME_SIZE];        /**< The value that is. */
    char part[TB_MUSICXML_ERROR_NAME_SIZE];         /**< The ID of the part it is in. */
    char measure[TB_MUSICXML_ERROR_NAME_SIZE];      /**< The number of the measure it is in. */
    char expected[TB_MUSICXML_ERROR_EXPECTED_SIZE]; /**< What may be there instead. */
} tb_musicxml_error;

/**
 * @brief Hold a document to the schema of MusicXML 4.0.
 *
 * Scores by part and by measure (`score-partwise`, `score-timewise`) of every
 * version from 1.0 to 4.0 are held to the schema of 4.0, which was made to
 * accept the earlier ones. The first thing wrong is reported: the elements in
 * their order, then the IDs. tb_musicxml_read() is its counterpart for a whole file.
 * @param document Required; best parsed without #TB_XML_KEEP_COMMENTS, since a value that a kept
 * comment divides is unsupported. Not changed and not kept.
 * @param allocator Where memory for the score's IDs comes from until the call returns, or NULL
 * for the heap.
 * @param[out] error Optional; what is wrong; result OK and reason "" when nothing is.
 * @return OK, INVALID, UNSUPPORTED or NO_MEMORY.
 */
TB_API tb_musicxml_result tb_musicxml_validate(const tb_xml_document *document,
                                               const tb_allocator *allocator,
                                               tb_musicxml_error *error);

/* -------------------------------------------------------------------------
 * Scores.
 * ------------------------------------------------------------------------- */

/** @brief How to read a score. Zero-initialize for the defaults. */
typedef struct tb_musicxml_options
{
    /** The most bytes of the score as UTF-8, and of the file in an `.mxl`; 0 for
     * #TB_XML_DEFAULT_MAX_LENGTH. */
    size_t max_length;
    /** Where memory comes from that is given back before the call returns; NULL for the heap. */
    const tb_allocator *allocator;
} tb_musicxml_options;

/** @brief A score. Opaque and immutable; it lives in the arena it was read into. */
typedef struct tb_musicxml_score tb_musicxml_score;

/** @brief What a score says of itself. Each text is the score's, and empty when it says nothing. */
typedef struct tb_musicxml_info
{
    tb_text version;         /**< Of MusicXML: `4.0`. A score that gives none is of `1.0`. */
    bool is_timewise;        /**< The file has measures that hold parts, and not the reverse. */
    tb_text title;           /**< The movement's title, or the work's when it has none. */
    tb_text work_title;      /**< The title of the whole work. */
    tb_text work_number;     /**< Its number, as `Op. 9`. */
    tb_text movement_title;  /**< The title of this movement, or of the song. */
    tb_text movement_number; /**< Its number. */
    tb_text composer;        /**< The first creator who is a `composer`. */
    tb_text lyricist;        /**< The first who is a `lyricist` or a `poet`. */
    tb_text arranger;        /**< The first who is an `arranger`. */
    tb_text rights;          /**< The first statement of copyright. */
    tb_text software;        /**< The first program named as having written the file. */
    tb_text encoding_date;   /**< When it was written: `2027-01-31`. */
} tb_musicxml_info;

/** @brief A part: what one player reads. Its texts are the score's. */
typedef struct tb_musicxml_part
{
    tb_text id;           /**< Its ID, which no other part has. */
    tb_text name;         /**< Its name: `Piano`. */
    tb_text abbreviation; /**< What later systems call it: `Pno.`; empty when it has none. */
    size_t measure_count; /**< The score's count; 0 for a part that is listed and has no music. */
    tb_xml_node node;     /**< Its `score-part` element. */
} tb_musicxml_part;

/** @brief A measure of a part. */
typedef struct tb_musicxml_measure
{
    tb_text number;     /**< As printed, which need be no number: `12`, `X1`. The score's. */
    bool is_implicit;   /**< Its number is not counted nor shown, as a pickup's is not. */
    tb_xml_node node;   /**< The element that holds its music: `measure`, or `part` in a timewise
                             score. */
    tb_fraction start;  /**< When it begins, in quarter notes from the start of the score. */
    tb_fraction length; /**< How long it lasts: as far as the music of any part in it goes,
                             whatever the time signature says. Where no part has music, what the
                             signature says; 0 without one. */
    size_t first_note;  /**< Its first note among tb_musicxml_notes(). */
    size_t note_count;  /**< How many of them are its. */
} tb_musicxml_measure;

/**
 * @brief An instrument of a part, as a program that plays it should sound.
 *
 * A part mostly has one. A drummer's has one for each drum, and a doubler's one
 * for each horn. Its texts are the score's. The numbers are the file's, which
 * counts all of MIDI from 1: one more than what is sent.
 */
typedef struct tb_musicxml_instrument
{
    tb_text id;    /**< Its ID. */
    tb_text name;  /**< Its name: `Acoustic Snare`. */
    tb_text sound; /**< What it sounds like, of the format's list: `wind.reed.saxophone.alto`;
                        empty when the file does not say. */
    uint32_t midi_channel;   /**< The channel, 1 to 16; 0 when the file does not say. */
    uint32_t midi_bank;      /**< The bank, 1 to 16384; or 0. */
    uint32_t midi_program;   /**< The program, 1 to 128; or 0. */
    uint32_t midi_unpitched; /**< The note that a drum is played by, 1 to 128; or 0. */
    tb_fraction volume;      /**< A percentage of the loudest; 100 when the file does not say. */
    tb_fraction pan;         /**< Degrees from straight ahead, -90 at the left; or 0. */
    tb_xml_node node;        /**< Its `score-instrument` element. */
} tb_musicxml_instrument;

/** @brief No instrument, where the position of one among tb_musicxml_instruments() is given. */
#define TB_MUSICXML_NO_INSTRUMENT SIZE_MAX

/** @brief No note, where the position of one among tb_musicxml_notes() is given. */
#define TB_MUSICXML_NO_NOTE SIZE_MAX

/** @brief What a note is. */
typedef enum tb_musicxml_note_kind
{
    TB_MUSICXML_PITCHED,   /**< A note of a pitch. */
    TB_MUSICXML_UNPITCHED, /**< A note without one, as a drum's. */
    TB_MUSICXML_REST       /**< A silence. */
} tb_musicxml_note_kind;

/** @brief What a note is written as, each twice as long as the one before. */
typedef enum tb_musicxml_note_type
{
    TB_MUSICXML_TYPE_NONE,    /**< The file does not say. */
    TB_MUSICXML_TYPE_1024TH,  /**< A 1024th. */
    TB_MUSICXML_TYPE_512TH,   /**< A 512th. */
    TB_MUSICXML_TYPE_256TH,   /**< A 256th. */
    TB_MUSICXML_TYPE_128TH,   /**< A 128th. */
    TB_MUSICXML_TYPE_64TH,    /**< A 64th. */
    TB_MUSICXML_TYPE_32ND,    /**< A 32nd. */
    TB_MUSICXML_TYPE_16TH,    /**< A 16th. */
    TB_MUSICXML_TYPE_EIGHTH,  /**< An eighth. */
    TB_MUSICXML_TYPE_QUARTER, /**< A quarter note: the unit of time here. */
    TB_MUSICXML_TYPE_HALF,    /**< A half note. */
    TB_MUSICXML_TYPE_WHOLE,   /**< A whole note. */
    TB_MUSICXML_TYPE_BREVE,   /**< Two whole notes. */
    TB_MUSICXML_TYPE_LONG,    /**< Four. */
    TB_MUSICXML_TYPE_MAXIMA   /**< Eight. */
} tb_musicxml_note_type;

/** @brief How a note is repeated fast. */
typedef enum tb_musicxml_tremolo
{
    TB_MUSICXML_TREMOLO_NONE,      /**< It is not. */
    TB_MUSICXML_TREMOLO_SINGLE,    /**< By itself. */
    TB_MUSICXML_TREMOLO_START,     /**< In turns with the note that the next STOP is at. Both are
                                        written as long as the two of them last. */
    TB_MUSICXML_TREMOLO_STOP,      /**< It is the second of such a pair. */
    TB_MUSICXML_TREMOLO_UNMEASURED /**< As fast as can be: a drum's roll. */
} tb_musicxml_tremolo;

/**
 * @brief A note, or a rest.
 *
 * How long a note **lasts** and what it is **written as** are two things, and
 * a file says both: a swung eighth may last a third of a beat. `duration` is
 * what counts in time; `type`, `dots` and the tuplet's ratio are what is drawn.
 *
 * What a note's pitch **is** and which accidental is **printed** are two
 * things too: in G major an F sharp has an `alter` of 1 and no accidental.
 *
 * Time is in quarter notes, exactly. Texts are the score's.
 */
typedef struct tb_musicxml_note
{
    tb_xml_node node;           /**< Its element, which holds all else the file says of it. */
    tb_musicxml_note_kind kind; /**< What it is. */
    bool is_chord;              /**< It sounds with the note before it in the file, as one chord. */
    bool is_grace;              /**< A grace note: it has no time of its own, and lasts 0. */
    bool is_cue;                /**< A cue: to be read and not played. */
    bool is_measure_rest;       /**< A rest said to fill its measure. */
    char step;         /**< The pitch's letter as written, `A` to `G`. Of a rest or a note without
                            pitch, where it is drawn, or 0 when the file does not say. */
    int octave;        /**< The octave as written, 0 to 9: 4 begins at middle C. */
    tb_fraction alter; /**< Semitones the letter is altered by: -1 flat, 1/2 a quarter tone up. */
    tb_fraction sounding; /**< What sounds, in semitones as MIDI counts them, 60 at middle C: the
                               pitch as written, moved as its part's transposition says. 0 without
                               a pitch. */
    tb_fraction onset;    /**< When it begins, from the start of the score. */
    tb_fraction offset;   /**< When it begins, from the start of its measure. */
    tb_fraction duration; /**< How long it lasts. */
    size_t measure;       /**< The position of its measure. */
    tb_text voice;        /**< Its voice: `1` when the file does not say. */
    uint32_t staff;       /**< Its staff in the part, from 1, the uppermost. */
    tb_musicxml_note_type type; /**< What it is written as. */
    uint32_t dots;              /**< How many dots it is written with. */
    uint32_t actual_notes;      /**< In a tuplet, how many notes come in the time of */
    uint32_t normal_notes;      /**< this many: 3 and 2 in a triplet; 1 and 1 outside. */
    tb_text accidental;         /**< The accidental printed, as `sharp`; empty when none is. */
    tb_text notehead;           /**< The head it is drawn with, as `slash`; empty for the usual. */
    size_t instrument;          /**< Which of tb_musicxml_instruments() it is for: the one it names,
                                     or the part's only one; #TB_MUSICXML_NO_INSTRUMENT when the file
                                     does not say. */
    tb_musicxml_tremolo tremolo; /**< How it is repeated. */
    uint32_t tremolo_marks;      /**< Strokes through its stem, 0 to 8: 3 repeats it in 32nds. */
    bool has_fermata;            /**< It is held: a fermata is over it, or under it. */
    tb_text times;               /**< The times through that it is played, `1, 2`; empty for all.
                                      See tb_musicxml_is_for(). */
    bool begins_tie;             /**< The file says that a tie begins here. */
    bool ends_tie;               /**< The file says that a tie ends here. */
    tb_text begin_tie_times; /**< The times that the tie which begins here does; empty for all. */
    tb_text end_tie_times;   /**< The times that the tie which ends here does; empty for all. */
    size_t tied_to;          /**< The note that its tie goes to, or #TB_MUSICXML_NO_NOTE. */
    size_t tied_from;        /**< The note whose tie comes to it, or #TB_MUSICXML_NO_NOTE. */
} tb_musicxml_note;

/**
 * @brief A slur or a tuplet: what reaches from one note to another.
 *
 * Its ends are positions among tb_musicxml_notes(). One that the file begins
 * and never ends, or the reverse, as a slur into a second ending, has
 * #TB_MUSICXML_NO_NOTE for the end it lacks.
 */
typedef struct tb_musicxml_span
{
    size_t first_note; /**< The note it begins at. */
    size_t last_note;  /**< The note it ends at. */
    uint32_t number;   /**< The number the file tells it from others by, 1 to 16. */
    tb_xml_node node;  /**< The element that begins it, or ends it when nothing does. */
} tb_musicxml_span;

/**
 * @brief Read a score from a file's bytes.
 *
 * The file is XML, in UTF-8 or UTF-16, or an archive (`.mxl`) whose container names the score:
 * its bytes say which. The score is held to the schema, as tb_musicxml_validate() does, and then
 * to what the schema cannot say: that each part is in the part list, and comes once.
 * @param bytes The file; NULL only at length zero. Not kept.
 * @param length Its bytes.
 * @param options Limits, or NULL for the defaults.
 * @param arena Required; where the score lives, until the arena is reset or destroyed.
 * @param[out] score Required; the score, the arena's, valid until the arena is reset or
 * destroyed; NULL on failure.
 * @param[out] error Optional; what is wrong; result OK and reason "" when nothing is. In an
 * `.mxl` file, places are those of the file inside it.
 * @return OK, INVALID, UNSUPPORTED, TOO_LARGE or NO_MEMORY. On failure the arena is as it was.
 */
TB_API tb_musicxml_result tb_musicxml_read(const void *bytes, size_t length,
                                           const tb_musicxml_options *options, tb_arena *arena,
                                           const tb_musicxml_score **score,
                                           tb_musicxml_error *error);

/** @brief The XML a score was read from, which holds all the file says. @param score Required.
 * @return The document, the score's, valid until its arena is reset or destroyed; never NULL. */
TB_API const tb_xml_document *tb_musicxml_document(const tb_musicxml_score *score);

/** @brief What a score says of itself. @param score Required.
 * @return The score's, valid until its arena is reset or destroyed; never NULL. */
TB_API const tb_musicxml_info *tb_musicxml_info_of(const tb_musicxml_score *score);

/** @brief How many parts a score lists. @param score Required. @return The count, 1 or more. */
TB_API size_t tb_musicxml_part_count(const tb_musicxml_score *score);

/**
 * @brief A part by position, in the order of the part list.
 * @param score Required.
 * @param index Below tb_musicxml_part_count(); anything else is a contract violation.
 * @param[out] part Required; the part, its texts the score's.
 */
TB_API void tb_musicxml_part_at(const tb_musicxml_score *score, size_t index,
                                tb_musicxml_part *part);

/** @brief What is drawn at the left of a group of parts. */
typedef enum tb_musicxml_group_symbol
{
    TB_MUSICXML_GROUP_NONE,    /**< Nothing. */
    TB_MUSICXML_GROUP_BRACE,   /**< A brace, as of a piano's two staves. */
    TB_MUSICXML_GROUP_LINE,    /**< A line. */
    TB_MUSICXML_GROUP_BRACKET, /**< A bracket, as of the strings of an orchestra. */
    TB_MUSICXML_GROUP_SQUARE   /**< A square bracket, as of two violins within the strings. */
} tb_musicxml_group_symbol;

/** @brief How the barlines of a group of parts are drawn. */
typedef enum tb_musicxml_group_barline
{
    TB_MUSICXML_GROUP_BARLINE_APART,  /**< Over each part by itself, or the file does not say. */
    TB_MUSICXML_GROUP_BARLINE_COMMON, /**< Through all of them. */
    TB_MUSICXML_GROUP_BARLINE_BETWEEN /**< Between the staves and not over them: a Mensurstrich. */
} tb_musicxml_group_barline;

/** @brief Parts that belong together, as the winds of a band do. Groups may hold groups. */
typedef struct tb_musicxml_group
{
    tb_text name;                      /**< Its name; empty when it has none. */
    tb_text abbreviation;              /**< What later systems call it; empty when it has none. */
    tb_musicxml_group_symbol symbol;   /**< What is drawn before its parts. */
    tb_musicxml_group_barline barline; /**< How its barlines are drawn. */
    bool has_common_time; /**< A time signature is drawn once, over all of its parts. */
    size_t first_part;    /**< The first of its parts; those of a group follow one another. */
    size_t part_count;    /**< How many there are. */
    tb_xml_node node;     /**< The `part-group` element that it begins with. */
} tb_musicxml_group;

/** @brief The groups of the parts of a score, in the order they begin: an outer before an inner.
 *
 * A group that the file does not end goes on to the last part, and an end without a beginning is no
 * group.
 * @param score Required.
 * @param[out] count Required; how many there are.
 * @return The score's, valid until its arena is reset or destroyed; NULL when there are none. */
TB_API const tb_musicxml_group *tb_musicxml_groups(const tb_musicxml_score *score, size_t *count);

/**
 * @brief Find a part by its ID.
 * @param score Required.
 * @param id The ID: `P1`.
 * @param[out] index Required; its position, unchanged when there is none.
 * @return false when no part has the ID.
 */
TB_API bool tb_musicxml_find_part(const tb_musicxml_score *score, tb_text id, size_t *index);

/** @brief How many measures a score has, which each part with music has too.
 * @param score Required. @return The count. */
TB_API size_t tb_musicxml_measure_count(const tb_musicxml_score *score);

/**
 * @brief A measure of a part, found at once whatever its position.
 * @param score Required.
 * @param part Below tb_musicxml_part_count(); anything else is a contract violation.
 * @param index From 0, below the part's `measure_count`; anything else is a contract violation.
 * It is a position in the file, and not the number that is printed.
 * @param[out] measure Required; the measure, its number the score's.
 */
TB_API void tb_musicxml_measure_at(const tb_musicxml_score *score, size_t part, size_t index,
                                   tb_musicxml_measure *measure);

/**
 * @brief All the notes and rests of a part, in the order of time.
 *
 * Those of one measure are together (tb_musicxml_measure::first_note). Notes
 * that begin together are in the file's order, so that grace notes come before
 * the note they lead to, and a chord's notes after its first unless another
 * voice's are between. Walking the array allocates nothing and takes no lock.
 * @param score Required.
 * @param part Below tb_musicxml_part_count(); anything else is a contract violation.
 * @param[out] count Required; how many there are.
 * @return The notes, the score's, valid until its arena is reset or destroyed; NULL when there
 * are none.
 */
TB_API const tb_musicxml_note *tb_musicxml_notes(const tb_musicxml_score *score, size_t part,
                                                 size_t *count);

/** @brief Whether what is for some times through the music only is for one of them.
 *
 * Repeats, notes, ties, lyrics, tempos and jumps may each be for some times.
 * @param times Whole numbers between commas, `1, 2`, as a score has them; empty for all times.
 * @param time Which time, from 1: that of a tb_musicxml_passage or a tb_musicxml_event.
 * @return true when `times` have that one, or are empty. */
TB_API bool tb_musicxml_is_for(tb_text times, uint32_t time);

/**
 * @brief Find the first note of a part that begins at a time or after it, by binary search.
 * @param score Required.
 * @param part Below tb_musicxml_part_count(); anything else is a contract violation.
 * @param time Quarter notes from the start of the score.
 * @return Its position among tb_musicxml_notes(), or their count when every note begins before.
 */
TB_API size_t tb_musicxml_find_note(const tb_musicxml_score *score, size_t part, tb_fraction time);

/**
 * @brief Find the measure a time is in, by binary search.
 * @param score Required.
 * @param time Quarter notes from the start of the score. Where one measure ends and the next
 * begins, it is in the next.
 * @param[out] index Required; the measure's position, unchanged when there is none.
 * @return false when the time is before the score or at its end or after.
 */
TB_API bool tb_musicxml_find_measure(const tb_musicxml_score *score, tb_fraction time,
                                     size_t *index);

/**
 * @brief How long a written note is, before a tuplet changes it: a dotted half is 3.
 * @param type What it is written as.
 * @param dots How many dots it has.
 * @param[out] length Required; quarter notes, unchanged on failure.
 * @return false when the type is NONE, and when there are more dots than can be held, which
 * takes more than 53.
 */
TB_API bool tb_musicxml_written_length(tb_musicxml_note_type type, uint32_t dots,
                                       tb_fraction *length);

/**
 * @brief How long a note sounds with all the notes it is tied to after it.
 *
 * A note's `duration` is its own. A note with a `tied_from` is not struck
 * again: what is played begins at the first note of a tie and lasts this long,
 * to the end of the last.
 * @param score Required.
 * @param part Below tb_musicxml_part_count(); anything else is a contract violation.
 * @param note A position among the part's tb_musicxml_notes(); anything else is a contract
 * violation.
 * @param[out] length Required; quarter notes, unchanged on failure.
 * @return false when the length is beyond what can be held.
 */
TB_API bool tb_musicxml_tied_length(const tb_musicxml_score *score, size_t part, size_t note,
                                    tb_fraction *length);

/** @brief The instruments of a part, in the order of the file.
 * @param score Required.
 * @param part Below tb_musicxml_part_count(); anything else is a contract violation.
 * @param[out] count Required; how many there are.
 * @return The score's, valid until its arena is reset or destroyed; NULL when there are none. */
TB_API const tb_musicxml_instrument *tb_musicxml_instruments(const tb_musicxml_score *score,
                                                             size_t part, size_t *count);

/** @brief The slurs of a part, in the order they begin.
 * @param score Required.
 * @param part Below tb_musicxml_part_count(); anything else is a contract violation.
 * @param[out] count Required; how many there are.
 * @return The score's, valid until its arena is reset or destroyed; NULL when there are none. */
TB_API const tb_musicxml_span *tb_musicxml_slurs(const tb_musicxml_score *score, size_t part,
                                                 size_t *count);

/** @brief The tuplets drawn in a part, in the order they begin: one in another comes after it.
 *
 * These are brackets and numbers to draw. How long notes last is theirs to say.
 * @param score Required.
 * @param part Below tb_musicxml_part_count(); anything else is a contract violation.
 * @param[out] count Required; how many there are.
 * @return The score's, valid until its arena is reset or destroyed; NULL when there are none. */
TB_API const tb_musicxml_span *tb_musicxml_tuplets(const tb_musicxml_score *score, size_t part,
                                                   size_t *count);

/* -------------------------------------------------------------------------
 * What is written at notes: signs and lyrics.
 * ------------------------------------------------------------------------- */

/** @brief Which end of a line that reaches over notes something is. */
typedef enum tb_musicxml_end
{
    TB_MUSICXML_END_NONE,     /**< None: it reaches nowhere, or the file does not say. */
    TB_MUSICXML_END_START,    /**< It begins here. */
    TB_MUSICXML_END_CONTINUE, /**< It goes on. */
    TB_MUSICXML_END_STOP      /**< It ends here. */
} tb_musicxml_end;

/** @brief What a sign is about. */
typedef enum tb_musicxml_sign_family
{
    /** How a note is struck and left: `staccato`, `accent`, `tenuto`, `scoop`, `breath-mark`. */
    TB_MUSICXML_SIGN_ARTICULATION,
    /** Notes around the note: `trill-mark`, `turn`, `mordent`, `wavy-line`, `tremolo`. */
    TB_MUSICXML_SIGN_ORNAMENT,
    /** How it is done: `fingering`, `string`, `fret`, `up-bow`, `harmonic`, `bend`. */
    TB_MUSICXML_SIGN_TECHNIQUE,
    /** How loud this note is: `p`, `sfz`. Those of the music are marks. */
    TB_MUSICXML_SIGN_DYNAMICS,
    /** A chord spread out, or not to be: `arpeggiate`, `non-arpeggiate`. */
    TB_MUSICXML_SIGN_ARPEGGIO,
    /** A line to another note: `glissando`, `slide`. */
    TB_MUSICXML_SIGN_GLIDE,
    /** `fermata`; its text is its shape, empty for the usual. */
    TB_MUSICXML_SIGN_FERMATA,
    /** An accidental over the note, or of the ornament before it: `accidental-mark`. */
    TB_MUSICXML_SIGN_ACCIDENTAL,
    /** Something that the format has no name for: `other-notation`. */
    TB_MUSICXML_SIGN_OTHER
} tb_musicxml_sign_family;

/**
 * @brief A sign at a note.
 *
 * Ties, slurs and tuplets are none: the notes have the first, and
 * tb_musicxml_slurs() and tb_musicxml_tuplets() give the others. Its texts are
 * the score's.
 */
typedef struct tb_musicxml_sign
{
    size_t note;                    /**< Which of tb_musicxml_notes() it is at. */
    tb_musicxml_sign_family family; /**< What it is about. */
    tb_text name;                   /**< What it is, as the format names its element: `staccato`. */
    tb_text text; /**< What it says: the finger of a `fingering`, the number of a `string`, the
                       name of an accidental; empty when it says nothing. */
    tb_musicxml_end end; /**< Of a line, which end. */
    uint32_t number;     /**< The number that the file tells it from others by; 1 without one. */
    tb_xml_node node;    /**< Its element, which holds all else: a bend's steps, a placement. */
} tb_musicxml_sign;

/** @brief The signs of a part, in the order of its notes, and of the file at one note.
 * @param score Required.
 * @param part Below tb_musicxml_part_count(); anything else is a contract violation.
 * @param[out] count Required; how many there are.
 * @return The score's, valid until its arena is reset or destroyed; NULL when there are none. */
TB_API const tb_musicxml_sign *tb_musicxml_signs(const tb_musicxml_score *score, size_t part,
                                                 size_t *count);

/** @brief What is sung at a note. */
typedef enum tb_musicxml_lyric_kind
{
    TB_MUSICXML_LYRIC_TEXT,     /**< A syllable, or a part of one. */
    TB_MUSICXML_LYRIC_LINE,     /**< The syllable before, held: a line is drawn. */
    TB_MUSICXML_LYRIC_LAUGHING, /**< Laughing. */
    TB_MUSICXML_LYRIC_HUMMING   /**< Humming. */
} tb_musicxml_lyric_kind;

/** @brief Where in its word a syllable is. */
typedef enum tb_musicxml_syllable
{
    TB_MUSICXML_SYLLABLE_SINGLE, /**< It is the word. */
    TB_MUSICXML_SYLLABLE_BEGIN,  /**< The first: a hyphen follows it. */
    TB_MUSICXML_SYLLABLE_MIDDLE, /**< Between others. */
    TB_MUSICXML_SYLLABLE_END     /**< The last. */
} tb_musicxml_syllable;

/**
 * @brief What is sung at a note in one verse: a syllable mostly.
 *
 * A note on which two syllables are sung has one of these for each, and so has
 * a syllable that is written in two fonts. Its texts are the score's.
 */
typedef struct tb_musicxml_lyric
{
    size_t note;                 /**< Which of tb_musicxml_notes() it is sung at. */
    tb_musicxml_lyric_kind kind; /**< What it is. */
    tb_text verse; /**< The verse, by the name that the file gives it: `1`, which it is without. */
    tb_text name;  /**< What the verse is called: `chorus`; empty mostly. */
    tb_text times; /**< The times through that it is sung, `1, 2`; empty for all. */
    tb_text text;  /**< What is sung, with its white space; empty of any kind but a text. */
    tb_musicxml_syllable syllable; /**< Where in its word it is. */
    bool is_elided;                /**< It is sung on the same note as the syllable before it. */
    bool is_same_syllable;         /**< It goes on with the syllable before it. */
    bool has_line;                 /**< It is held over the notes after it: a line is drawn. */
    tb_musicxml_end line_end;      /**< Of a LINE, which end, when the file says. */
    tb_xml_node node;              /**< Its `lyric` element. */
} tb_musicxml_lyric;

/** @brief The lyrics of a part, in the order of its notes, and of the file at one note.
 * @param score Required.
 * @param part Below tb_musicxml_part_count(); anything else is a contract violation.
 * @param[out] count Required; how many there are.
 * @return The score's, valid until its arena is reset or destroyed; NULL when there are none. */
TB_API const tb_musicxml_lyric *tb_musicxml_lyrics(const tb_musicxml_score *score, size_t part,
                                                   size_t *count);

/* -------------------------------------------------------------------------
 * Keys, time signatures, clefs and transpositions.
 *
 * Each is a change that holds from its time on, until the next for its staff.
 * ------------------------------------------------------------------------- */

/** @brief The most staves a part may have. A staff beyond it is TB_MUSICXML_TOO_LARGE. */
#define TB_MUSICXML_MOST_STAVES ((uint32_t)64)

/** @brief Where in a part something changes. */
typedef struct tb_musicxml_place
{
    tb_fraction onset; /**< When, in quarter notes from the start of the score. */
    size_t measure;    /**< The position of its measure. */
    uint32_t staff;    /**< The staff it is for, from 1; 0 when it is for all of the part's. */
    tb_xml_node node;  /**< Its element, which holds all else the file says of it. */
} tb_musicxml_place;

/** @brief A key signature. */
typedef struct tb_musicxml_key
{
    tb_musicxml_place place; /**< Where it begins to hold. */
    bool is_traditional;     /**< It is one of the circle of fifths, and not a list of its own. */
    int32_t fifths;          /**< Sharps, or flats below zero; 0 when it is not traditional. */
    tb_text mode;            /**< `major`, `minor` or another; empty when the file does not say. */
    tb_fraction alters[7];   /**< Semitones it alters each letter by, from `C` to `B`. */
} tb_musicxml_key;

/** @brief A time signature. */
typedef struct tb_musicxml_time
{
    tb_musicxml_place place; /**< Where it begins to hold. */
    bool is_senza_misura;    /**< It says that there is none; all below is 0. */
    uint32_t beats;     /**< The number above, 5 for `3+2`: of the first when there are more. */
    uint32_t beat_type; /**< The number below: of the first when there are more. */
    uint32_t fraction_count; /**< How many it is the sum of: 2 for 2/4 + 3/8, and mostly 1. */
    tb_fraction length;      /**< Quarter notes of a whole measure. */
} tb_musicxml_time;

/** @brief A clef. */
typedef struct tb_musicxml_clef
{
    tb_musicxml_place place; /**< Where it begins to hold. */
    tb_text sign;            /**< `G`, `F`, `C`, `percussion`, `TAB`, `jianpu` or `none`. */
    int32_t line;            /**< The line it is on, from 1, the lowest; 0 when it needs none. */
    int32_t octave_change;   /**< Octaves the staff sounds above it: -1 for a tenor's. A pitch is
                                  written with that in it already. */
} tb_musicxml_clef;

/** @brief What is added to a written pitch to have the one that sounds. */
typedef struct tb_musicxml_transposition
{
    tb_musicxml_place place; /**< Where it begins to hold. */
    int32_t diatonic;        /**< Letters, without the octaves: -1 for a B flat trumpet. What the
                                  semitones mostly are when the file does not say. */
    tb_fraction chromatic;   /**< Semitones, without the octaves: -2 for a B flat trumpet. */
    int32_t octave_change;   /**< Octaves. */
    int32_t doubling;        /**< An octave it is doubled at besides: -1 below, 1 above, 0 none. */
} tb_musicxml_transposition;

/** @brief A pitch, spelled. */
typedef struct tb_musicxml_pitch
{
    char step;         /**< Its letter, `A` to `G`. */
    int64_t octave;    /**< Its octave: 4 begins at middle C. */
    tb_fraction alter; /**< Semitones the letter is altered by. */
} tb_musicxml_pitch;

/** @brief The key signatures of a part, in the order of time.
 * @param score Required.
 * @param part Below tb_musicxml_part_count(); anything else is a contract violation.
 * @param[out] count Required; how many there are.
 * @return The score's, valid until its arena is reset or destroyed; NULL when there are none. */
TB_API const tb_musicxml_key *tb_musicxml_keys(const tb_musicxml_score *score, size_t part,
                                               size_t *count);

/** @brief The time signatures of a part, in the order of time.
 * @param score Required.
 * @param part Below tb_musicxml_part_count(); anything else is a contract violation.
 * @param[out] count Required; how many there are.
 * @return The score's, valid until its arena is reset or destroyed; NULL when there are none. */
TB_API const tb_musicxml_time *tb_musicxml_times(const tb_musicxml_score *score, size_t part,
                                                 size_t *count);

/** @brief The clefs of a part, in the order of time, without those drawn in addition to another.
 * @param score Required.
 * @param part Below tb_musicxml_part_count(); anything else is a contract violation.
 * @param[out] count Required; how many there are.
 * @return The score's, valid until its arena is reset or destroyed; NULL when there are none. */
TB_API const tb_musicxml_clef *tb_musicxml_clefs(const tb_musicxml_score *score, size_t part,
                                                 size_t *count);

/** @brief The transpositions of a part, in the order of time.
 * @param score Required.
 * @param part Below tb_musicxml_part_count(); anything else is a contract violation.
 * @param[out] count Required; how many there are.
 * @return The score's, valid until its arena is reset or destroyed; NULL when there are none. */
TB_API const tb_musicxml_transposition *tb_musicxml_transpositions(const tb_musicxml_score *score,
                                                                   size_t part, size_t *count);

/**
 * @brief The key signature that holds on a staff at a time.
 *
 * This and its like search by halves, and then step back over changes for other staves.
 * @param score Required.
 * @param part Below tb_musicxml_part_count(); anything else is a contract violation.
 * @param staff The staff, from 1.
 * @param time Quarter notes from the start of the score.
 * @return The score's, valid until its arena is reset or destroyed; NULL when there is none yet.
 */
TB_API const tb_musicxml_key *tb_musicxml_key_at(const tb_musicxml_score *score, size_t part,
                                                 uint32_t staff, tb_fraction time);

/**
 * @brief Find how a note would be read if no accidental were printed at it.
 *
 * An accidental holds for its line or space until the measure ends; without one
 * the key signature holds. A note needs an accidental where its `alter` is
 * another than this, unless it is tied from the measure before, which needs none
 * and after which the key holds again. What is found is of the notes' pitches and
 * not of what the file prints, so that a file without accidentals has them.
 *
 * It looks back through the note's measure, and no further.
 * @param score Required.
 * @param part Below tb_musicxml_part_count(); anything else is a contract violation.
 * @param note A position among the part's tb_musicxml_notes(); anything else is a contract
 * violation.
 * @return Semitones, as a note's `alter`; 0 for a note without pitch and a rest.
 */
TB_API tb_fraction tb_musicxml_alter_in_force(const tb_musicxml_score *score, size_t part,
                                              size_t note);

/** @brief The time signature that holds on a staff at a time.
 * @param score Required.
 * @param part Below tb_musicxml_part_count(); anything else is a contract violation.
 * @param staff The staff, from 1. @param time Quarter notes from the start of the score.
 * @return The score's, valid until its arena is reset or destroyed; NULL when there is none yet. */
TB_API const tb_musicxml_time *tb_musicxml_time_at(const tb_musicxml_score *score, size_t part,
                                                   uint32_t staff, tb_fraction time);

/** @brief The clef that holds on a staff at a time.
 * @param score Required.
 * @param part Below tb_musicxml_part_count(); anything else is a contract violation.
 * @param staff The staff, from 1. @param time Quarter notes from the start of the score.
 * @return The score's, valid until its arena is reset or destroyed; NULL when there is none yet. */
TB_API const tb_musicxml_clef *tb_musicxml_clef_at(const tb_musicxml_score *score, size_t part,
                                                   uint32_t staff, tb_fraction time);

/** @brief The transposition that holds on a staff at a time.
 * @param score Required.
 * @param part Below tb_musicxml_part_count(); anything else is a contract violation.
 * @param staff The staff, from 1. @param time Quarter notes from the start of the score.
 * @return The score's, valid until its arena is reset or destroyed; NULL when there is none, and
 * what is written is what sounds. */
TB_API const tb_musicxml_transposition *tb_musicxml_transposition_at(const tb_musicxml_score *score,
                                                                     size_t part, uint32_t staff,
                                                                     tb_fraction time);

/**
 * @brief Spell the pitch that a note sounds as: a trumpet's written `D` as `C`.
 * @param note Required; a note with a pitch; any other is a contract violation.
 * @param transposition What holds for it (tb_musicxml_transposition_at()), or NULL for none.
 * @param[out] pitch Required; the pitch, unchanged on failure.
 * @return false when the alteration is beyond what can be held.
 */
TB_API bool tb_musicxml_concert_pitch(const tb_musicxml_note *note,
                                      const tb_musicxml_transposition *transposition,
                                      tb_musicxml_pitch *pitch);

/* -------------------------------------------------------------------------
 * Chord symbols.
 * ------------------------------------------------------------------------- */

/** @brief What a chord is before its degrees change it. */
typedef enum tb_musicxml_chord_kind
{
    TB_MUSICXML_CHORD_MAJOR,              /**< `C`. */
    TB_MUSICXML_CHORD_MINOR,              /**< `Cm`. */
    TB_MUSICXML_CHORD_AUGMENTED,          /**< `C+`. */
    TB_MUSICXML_CHORD_DIMINISHED,         /**< `Cdim`. */
    TB_MUSICXML_CHORD_DOMINANT,           /**< `C7`. */
    TB_MUSICXML_CHORD_MAJOR_SEVENTH,      /**< `Cmaj7`. */
    TB_MUSICXML_CHORD_MINOR_SEVENTH,      /**< `Cm7`. */
    TB_MUSICXML_CHORD_DIMINISHED_SEVENTH, /**< `Cdim7`. */
    TB_MUSICXML_CHORD_AUGMENTED_SEVENTH,  /**< `C+7`. */
    TB_MUSICXML_CHORD_HALF_DIMINISHED,    /**< `Cm7(b5)`. */
    TB_MUSICXML_CHORD_MAJOR_MINOR,        /**< `Cm(maj7)`. */
    TB_MUSICXML_CHORD_MAJOR_SIXTH,        /**< `C6`. */
    TB_MUSICXML_CHORD_MINOR_SIXTH,        /**< `Cm6`. */
    TB_MUSICXML_CHORD_DOMINANT_NINTH,     /**< `C9`. */
    TB_MUSICXML_CHORD_MAJOR_NINTH,        /**< `Cmaj9`. */
    TB_MUSICXML_CHORD_MINOR_NINTH,        /**< `Cm9`. */
    TB_MUSICXML_CHORD_DOMINANT_11TH,      /**< `C11`. */
    TB_MUSICXML_CHORD_MAJOR_11TH,         /**< `Cmaj11`. */
    TB_MUSICXML_CHORD_MINOR_11TH,         /**< `Cm11`. */
    TB_MUSICXML_CHORD_DOMINANT_13TH,      /**< `C13`. */
    TB_MUSICXML_CHORD_MAJOR_13TH,         /**< `Cmaj13`. */
    TB_MUSICXML_CHORD_MINOR_13TH,         /**< `Cm13`. */
    TB_MUSICXML_CHORD_SUSPENDED_SECOND,   /**< `Csus2`. */
    TB_MUSICXML_CHORD_SUSPENDED_FOURTH,   /**< `Csus4`. */
    TB_MUSICXML_CHORD_NEAPOLITAN,         /**< A Neapolitan sixth. */
    TB_MUSICXML_CHORD_ITALIAN,            /**< An Italian sixth. */
    TB_MUSICXML_CHORD_FRENCH,             /**< A French sixth. */
    TB_MUSICXML_CHORD_GERMAN,             /**< A German sixth. */
    TB_MUSICXML_CHORD_PEDAL,              /**< A bass held alone. */
    TB_MUSICXML_CHORD_POWER,              /**< `C5`: root and fifth. */
    TB_MUSICXML_CHORD_TRISTAN,            /**< The Tristan chord. */
    TB_MUSICXML_CHORD_OTHER,              /**< What its degrees add to the root, and no more. */
    TB_MUSICXML_CHORD_NONE                /**< No chord: `N.C.`. */
} tb_musicxml_chord_kind;

/** @brief What a degree does to a chord. */
typedef enum tb_musicxml_degree_change
{
    TB_MUSICXML_DEGREE_ADD,     /**< It is there besides, as the 9 of `C(add9)`. */
    TB_MUSICXML_DEGREE_ALTER,   /**< It is raised or lowered, as the 5 of `C7(b5)`. */
    TB_MUSICXML_DEGREE_SUBTRACT /**< It is left out, as the 3 of `C7(no3)`. */
} tb_musicxml_degree_change;

/** @brief A degree that a chord symbol adds, alters or leaves out. */
typedef struct tb_musicxml_degree
{
    tb_musicxml_degree_change change; /**< What it does. */
    uint32_t value;                   /**< Which: 1 is the root, and 9 the ninth. */
    tb_fraction alter;                /**< Semitones: -1 for the `b9`. */
} tb_musicxml_degree;

/** @brief A tone of a chord. */
typedef struct tb_musicxml_tone
{
    uint32_t degree;       /**< Which of the chord's it is: 1 is the root, and 9 the ninth. */
    tb_fraction semitones; /**< Above the root: 4 for a major third, 13 for a `b9`. */
} tb_musicxml_tone;

/** @brief The most degrees a chord symbol may have. More are TB_MUSICXML_TOO_LARGE. */
#define TB_MUSICXML_MOST_DEGREES ((size_t)64)

/** @brief Where a finger of a chord diagram is. */
typedef struct tb_musicxml_diagram_note
{
    uint32_t string; /**< The string it is on, from 1, the highest in pitch. */
    uint32_t fret;   /**< The fret it is at, counted on the instrument; 0 for an open string. */
    tb_text finger;  /**< The finger, as `3`; empty when the file does not say. */
    tb_musicxml_end
        barre; /**< Which end of a barre: it begins at the lowest string that it covers. */
} tb_musicxml_diagram_note;

/** @brief How a chord is fingered on a fretted instrument: the grid over a chord symbol. */
typedef struct tb_musicxml_diagram
{
    uint32_t strings;    /**< How many strings are drawn. */
    uint32_t frets;      /**< How many frets are drawn. */
    uint32_t first_fret; /**< The fret at the top: 1 when the file does not say. */
    tb_text unplayed;    /**< What is over a string that has no note, as `x`; empty for nothing, or
                              when the file does not say. */
    const tb_musicxml_diagram_note *notes; /**< In the order of the file. The score's. */
    size_t note_count;                     /**< How many there are, one at the least. */
    tb_xml_node node;                      /**< Its `frame` element. */
} tb_musicxml_diagram;

/**
 * @brief A chord symbol, as it is above a lead sheet's staff.
 *
 * What it is made of is told apart, so that nobody need read `G7(b9)/B`: a
 * `root_step` of `G`, a `kind` of DOMINANT, a degree 9 altered by -1, a
 * `bass_step` of `B`, and tones 1, 3, 5, 7 and 9 of 0, 4, 7, 10 and 13
 * semitones. Roots and basses are as written, so a transposed part's are too
 * (tb_musicxml_concert_letter()).
 */
typedef struct tb_musicxml_chord
{
    tb_musicxml_place place;     /**< When it begins, its offset counted, and its element. */
    tb_fraction length;          /**< Until the part's next, or the end of the score. */
    bool is_alternate;           /**< It is said to be another reading of the one before. */
    uint32_t stack;              /**< In a polychord, 0 for the first and 1 for the one under it. */
    char root_step;              /**< The root's letter; 0 when a numeral or a function is given. */
    tb_fraction root_alter;      /**< Semitones the root is altered by, or the numeral. */
    uint32_t numeral;            /**< The degree of the key it is on, 1 to 7; 0 when a root is. */
    tb_text function;            /**< A Roman numeral as older files write it: `V`; or empty. */
    tb_musicxml_chord_kind kind; /**< What it is, before its degrees. */
    tb_text kind_text;           /**< How the file would have the kind shown: `maj7`; or empty. */
    int32_t inversion;           /**< 0 for none, 1 for the first; -1 when the file does not say. */
    char bass_step;              /**< The letter after the slash; 0 when there is none. */
    tb_fraction bass_alter;      /**< Semitones the bass is altered by. */
    const tb_musicxml_degree *degrees; /**< What changes it, in the file's order. The score's. */
    size_t degree_count;               /**< How many there are. */
    const tb_musicxml_tone *tones;     /**< All it has, degrees counted, from the lowest degree.
                                            The score's. */
    size_t tone_count; /**< How many there are; 0 for NONE and for the kinds that are named for a
                            use and not for tones, from NEAPOLITAN to PEDAL, and TRISTAN. */
    const tb_musicxml_diagram *diagram; /**< How it is fingered, or NULL. Chords of one stack have
                                             the same one. The score's. */
} tb_musicxml_chord;

/** @brief The chord symbols of a part, in the order of time.
 * @param score Required.
 * @param part Below tb_musicxml_part_count(); anything else is a contract violation.
 * @param[out] count Required; how many there are.
 * @return The score's, valid until its arena is reset or destroyed; NULL when there are none. */
TB_API const tb_musicxml_chord *tb_musicxml_chords(const tb_musicxml_score *score, size_t part,
                                                   size_t *count);

/**
 * @brief The chord symbol that holds at a time, found by halves.
 * @param score Required.
 * @param part Below tb_musicxml_part_count(); anything else is a contract violation.
 * @param time Quarter notes from the start of the score.
 * @return The first of its stack and no alternate, the score's, valid until its arena is reset or
 * destroyed; NULL when there is none yet.
 */
TB_API const tb_musicxml_chord *tb_musicxml_chord_at(const tb_musicxml_score *score, size_t part,
                                                     tb_fraction time);

/**
 * @brief Name a kind of chord as the format does: "major-seventh".
 * @param kind Any value; one that is no kind is named "unknown kind".
 * @return A string with static storage duration; never NULL.
 */
TB_API const char *tb_musicxml_chord_kind_name(tb_musicxml_chord_kind kind);

/**
 * @brief Spell a letter that a transposed part writes, as a chord's root, as it sounds.
 * @param step The letter, `A` to `G`; anything else is a contract violation.
 * @param alter Semitones it is altered by.
 * @param transposition What holds for it (tb_musicxml_transposition_at()), or NULL for none.
 * @param[out] pitch Required; the letter and its alteration, unchanged on failure. Its octave is
 * that of a letter written in octave 4.
 * @return false when the alteration is beyond what can be held.
 */
TB_API bool tb_musicxml_concert_letter(char step, tb_fraction alter,
                                       const tb_musicxml_transposition *transposition,
                                       tb_musicxml_pitch *pitch);

/* -------------------------------------------------------------------------
 * Marks: the form of a score, its tempo, and what is written over its staves.
 * ------------------------------------------------------------------------- */

/** @brief What a mark says. */
typedef enum tb_musicxml_mark_kind
{
    /** The music between here and the repeat's end is played again. */
    TB_MUSICXML_MARK_REPEAT_START,
    /** Go back to the repeat's start; `count` is how often the music is played in all. */
    TB_MUSICXML_MARK_REPEAT_END,
    /** A volta bracket begins: played only the `times` it is for. */
    TB_MUSICXML_MARK_ENDING_START,
    /** The bracket ends. */
    TB_MUSICXML_MARK_ENDING_END,
    /** Where a dal segno goes back to. */
    TB_MUSICXML_MARK_SEGNO,
    /** Where a to coda goes on to. */
    TB_MUSICXML_MARK_CODA,
    /** Go on to the coda, once the music has gone back. */
    TB_MUSICXML_MARK_TO_CODA,
    /** Go back to the beginning. */
    TB_MUSICXML_MARK_DA_CAPO,
    /** Go back to the segno. */
    TB_MUSICXML_MARK_DAL_SEGNO,
    /** Stop here, once the music has gone back. */
    TB_MUSICXML_MARK_FINE,
    /** The tempo to play at from here on. */
    TB_MUSICXML_MARK_TEMPO,
    /** How to play pairs of short notes from here on. */
    TB_MUSICXML_MARK_SWING,
    /** A metronome mark as it is printed. */
    TB_MUSICXML_MARK_METRONOME,
    /** A rehearsal mark: `A`, `Bridge`. */
    TB_MUSICXML_MARK_REHEARSAL,
    /** Words over or under the staff: `Medium swing`, `D.S. al Coda`. */
    TB_MUSICXML_MARK_WORDS,
    /** A fermata over a barline. One over a note is the note's. */
    TB_MUSICXML_MARK_FERMATA,
    /** The next `count` measures are rests, drawn as one. */
    TB_MUSICXML_MARK_MULTIPLE_REST,
    /** From here, measures are drawn as repeating the `count` before. */
    TB_MUSICXML_MARK_MEASURE_REPEAT_START,
    /** From here they are not. */
    TB_MUSICXML_MARK_MEASURE_REPEAT_END,
    /** From here, beats are drawn as repeating the one before. */
    TB_MUSICXML_MARK_BEAT_REPEAT_START,
    /** From here they are not. */
    TB_MUSICXML_MARK_BEAT_REPEAT_END,
    /** From here, slashes are drawn in place of notes. */
    TB_MUSICXML_MARK_SLASHES_START,
    /** From here they are not. */
    TB_MUSICXML_MARK_SLASHES_END,
    /** How loud to play from here on, in `loudness`. */
    TB_MUSICXML_MARK_LOUDNESS,
    /** How loud, as it is printed: `mf`, `sfz`. */
    TB_MUSICXML_MARK_DYNAMICS,
    /** An end of a hairpin; its text is `crescendo` or `diminuendo` where it begins. */
    TB_MUSICXML_MARK_WEDGE,
    /** The pedal of a piano; its text is what it does: `start`, `change`, `sostenuto`, `stop`. */
    TB_MUSICXML_MARK_PEDAL,
    /** An end of a line by which notes are printed `count` notes of the scale from where they are,
     *  as an 8va is. Its text is which way they are moved: `down` for an 8va, whose notes are
     *  printed lower than they sound. A note's pitch is what is meant, with no need to add this. */
    TB_MUSICXML_MARK_OCTAVE_SHIFT,
    /** An end of dashes, as follow `cresc.` */
    TB_MUSICXML_MARK_DASHES,
    /** An end of a bracket over the staff. */
    TB_MUSICXML_MARK_BRACKET,
    /** Anything else that is drawn. Its `name` says what: `harp-pedals`, `eyeglasses`, `symbol`. */
    TB_MUSICXML_MARK_OTHER
} tb_musicxml_mark_kind;

/**
 * @brief Something said between notes: where to go, how fast, or what is drawn there.
 *
 * What is played and what is printed are two things, as the format has them: a
 * `D.S. al Coda` is WORDS to draw, and a DAL_SEGNO where the file says that it
 * is one. Fields that a kind has no use for are 0, or empty.
 */
typedef struct tb_musicxml_mark
{
    tb_musicxml_place place;    /**< Where it is, and its element. */
    tb_musicxml_mark_kind kind; /**< What it says. */
    tb_text name;               /**< What its element is called, as the format has it: `wedge`. */
    tb_text text;    /**< As printed: words, a rehearsal mark, an ending's text, the number of a
                          metronome mark; a swing's style; the type of a wedge, a pedal and an
                          octave shift. Of SEGNO, CODA, DAL_SEGNO and TO_CODA the
                          name that pairs them, empty for a sign that is only drawn. */
    tb_text times;   /**< The times through that it is for, `1, 2`; empty for all, and for an ending
                          whose number the file does not know. See tb_musicxml_is_for(). */
    uint32_t count;  /**< Of REPEAT_END how often in all, 2 when the file does not say; of
                          MULTIPLE_REST and MEASURE_REPEAT_START how many measures; of
                          OCTAVE_SHIFT 8 for one octave, 15 for two. */
    uint32_t number; /**< Of what has two ends, the number that tells it from others at the same
                          time; 1 when the file gives none. */
    tb_musicxml_end end; /**< Of what has two ends, which; CONTINUE for what happens between. */
    bool after_jump;   /**< Of REPEAT_END: it is played again after a da capo or a dal segno too. */
    bool has_stems;    /**< Of SLASHES_START: the slashes show a rhythm. */
    tb_fraction tempo; /**< Of TEMPO and METRONOME, quarter notes a minute; 0 when the file
                            gives no number. */
    tb_fraction loudness;       /**< Of LOUDNESS, a percentage of a usual forte, which is 90 of the
                                     127 that a MIDI note may have; it may be over 100. */
    tb_musicxml_note_type beat; /**< Of METRONOME, the note that is counted; of SWING, the note that
                                     is played unevenly: an eighth or a 16th. */
    uint32_t beat_dots;         /**< Of METRONOME, the dots of that note. */
    uint32_t swing_first;       /**< Of SWING, how long the first of two is */
    uint32_t swing_second;      /**< to the second: 2 to 1 as a triplet, and 1 to 1 for straight. */
} tb_musicxml_mark;

/** @brief The marks of a part, in the order of time, and of the file where they are at one time.
 * @param score Required.
 * @param part Below tb_musicxml_part_count(); anything else is a contract violation.
 * @param[out] count Required; how many there are.
 * @return The score's, valid until its arena is reset or destroyed; NULL when there are none. */
TB_API const tb_musicxml_mark *tb_musicxml_marks(const tb_musicxml_score *score, size_t part,
                                                 size_t *count);

/**
 * @brief Name a kind of mark, for a log or a message: "repeat start".
 * @param kind Any value; one that is no kind is named "unknown kind".
 * @return A string with static storage duration; never NULL.
 */
TB_API const char *tb_musicxml_mark_kind_name(tb_musicxml_mark_kind kind);

/* -------------------------------------------------------------------------
 * The order a score is played in.
 * ------------------------------------------------------------------------- */

/** @brief Music that is played straight on, from one place in the score to another. */
typedef struct tb_musicxml_passage
{
    tb_fraction start;  /**< Where it begins in the score as written, in quarter notes. */
    tb_fraction end;    /**< Where it ends in the score as written. */
    tb_fraction played; /**< When it begins as the score is played, in quarter notes. */
    uint32_t time;      /**< Which time its music is played, from 1: the verse that is sung. */
} tb_musicxml_passage;

/** @brief A score in the order it is played in. */
typedef struct tb_musicxml_order
{
    const tb_musicxml_passage *passages; /**< One after another. NULL when nothing is played. */
    size_t passage_count;                /**< How many there are. */
    tb_fraction length;                  /**< How long all of them last, in quarter notes. */
} tb_musicxml_order;

/** @brief The most stretches of music between two marks that an order may play, one after another.
 * More are TB_MUSICXML_TOO_LARGE: repeats within repeats can ask for any number. */
#define TB_MUSICXML_MOST_PLAYED ((size_t)1 << 20)

/**
 * @brief Follow a score's repeats, endings and jumps, for the order it is played in.
 *
 * The score does not change: its notes stay as written, and the order says which
 * of them come when. It follows the marks of every part (tb_musicxml_marks()):
 * - A repeat goes back to the start of its own, the nearest that no other repeat
 *   has taken; without one, to the end of the repeat before, or the beginning.
 * - An ending is played the times it is for. One whose number the file does not
 *   know is for the time of its place: the second for the second.
 * - A da capo or a dal segno is taken the first time it is come to, and a to
 *   coda or a fine once one has been, unless they say which times they are for.
 * - After a da capo or a dal segno, a repeat that was played before is played
 *   once, with its last ending, unless it says otherwise.
 * @param score Required.
 * @param allocator Where memory to work in comes from until the call returns, or NULL for the heap.
 * @param arena Required; what the order is kept in. As it was when the call fails.
 * @param[out] order Required; empty on failure.
 * @param[out] error Optional; what is wrong; result OK and reason "" when nothing is.
 * @return OK; INVALID with #TB_MUSICXML_FAULT_REPEAT when an ending lacks its start or its end, or
 * a jump its sign; TOO_LARGE; or NO_MEMORY.
 */
TB_API tb_musicxml_result tb_musicxml_unfold(const tb_musicxml_score *score,
                                             const tb_allocator *allocator, tb_arena *arena,
                                             tb_musicxml_order *order, tb_musicxml_error *error);

/**
 * @brief Find what is played at a time, by halves.
 * @param order Required.
 * @param played Quarter notes from when the playing began.
 * @param[out] written Optional; the time in the score as written; unchanged when there is none.
 * @return The passage it is in, the order's, valid until its arena is reset or destroyed; NULL
 * before the first and from the end on.
 */
TB_API const tb_musicxml_passage *tb_musicxml_passage_at(const tb_musicxml_order *order,
                                                         tb_fraction played, tb_fraction *written);

/* -------------------------------------------------------------------------
 * Playback: what sounds, when, in seconds.
 * ------------------------------------------------------------------------- */

/** @brief From when on a score is played at a tempo. */
typedef struct tb_musicxml_tempo
{
    tb_fraction played; /**< When it begins as the score is played, in quarter notes. */
    double seconds;     /**< The same in seconds. */
    tb_fraction tempo;  /**< Quarter notes a minute. */
} tb_musicxml_tempo;

/** @brief A note that is struck, and held for all it is tied to. */
typedef struct tb_musicxml_event
{
    double seconds;       /**< When it is struck, in seconds from the beginning. */
    double duration;      /**< How many seconds it is held; 0 for a grace note. */
    tb_fraction played;   /**< When it is struck as the score is played, in quarter notes. */
    tb_fraction quarters; /**< How many quarter notes it is held. */
    size_t part;          /**< The position of its part. */
    size_t note;          /**< Its position among tb_musicxml_notes() of the part: its voice, staff
                               and measure, and the pitch it is `sounding` at. */
    uint32_t time;        /**< Which time its music is played, from 1. */
} tb_musicxml_event;

/** @brief How a score is played where it does not say. Zeros are the defaults. */
typedef struct tb_musicxml_playing
{
    double tempo;     /**< Quarter notes a minute until the score gives a tempo; 0 for 120. */
    bool is_straight; /**< Play even notes where the score asks for swing. */
} tb_musicxml_playing;

/**
 * @brief A score as it is played.
 *
 * All of it is worked out. Reading it allocates nothing and takes no lock, so
 * that an audio callback may walk its events.
 */
typedef struct tb_musicxml_playback
{
    tb_musicxml_order order;         /**< The order its music is played in. */
    const tb_musicxml_tempo *tempos; /**< At least one, the first at 0, in the order of time. */
    size_t tempo_count;              /**< How many there are. */
    /** In the order they are struck; those struck together by part, and then as they are written.
     * NULL when there are none. */
    const tb_musicxml_event *events;
    size_t event_count; /**< How many there are. */
    double duration;    /**< How many seconds the whole lasts. */
} tb_musicxml_playback;

/** @brief The most events a playback may have. More are TB_MUSICXML_TOO_LARGE. */
#define TB_MUSICXML_MOST_EVENTS ((size_t)1 << 22)

/**
 * @brief Work out what sounds when a score is played.
 *
 * It follows tb_musicxml_unfold(), and then:
 * - The tempo is what the file says to play at, or the number of a metronome
 *   mark where it says nothing more. Music that comes round again is at the
 *   tempo it was written at.
 * - Notes that are tied are one event, over a repeat and into an ending too.
 * - Where the score asks for swing, what begins or ends on the second of two
 *   notes is moved: an off-beat quarter as much as an eighth. Tuplets and
 *   shorter notes are left alone.
 * - Cue notes are not played. Fermatas and dynamics are the caller's to play.
 * @param score Required.
 * @param playing How to play what the score does not say, or NULL for the defaults.
 * @param allocator Where memory to work in comes from until the call returns, or NULL for the heap.
 * @param arena Required; what the playback is kept in. As it was when the call fails.
 * @param[out] playback Required; empty on failure.
 * @param[out] error Optional; what is wrong; result OK and reason "" when nothing is.
 * @return OK; INVALID with #TB_MUSICXML_FAULT_REPEAT when a repeat, an ending or a jump leads
 * nowhere; TOO_LARGE; or NO_MEMORY.
 */
TB_API tb_musicxml_result tb_musicxml_play(const tb_musicxml_score *score,
                                           const tb_musicxml_playing *playing,
                                           const tb_allocator *allocator, tb_arena *arena,
                                           tb_musicxml_playback *playback,
                                           tb_musicxml_error *error);

/** @brief When something is played, in seconds, by its tempos.
 * @param playback Required, and filled by tb_musicxml_play().
 * @param played Quarter notes as the score is played. @return The seconds. */
TB_API double tb_musicxml_seconds_at(const tb_musicxml_playback *playback, tb_fraction played);

/** @brief How far the playing is at a time: tb_musicxml_seconds_at() the other way round.
 * @param playback Required, and filled by tb_musicxml_play().
 * @param seconds Seconds from the beginning. @return Quarter notes as the score is played. */
TB_API double tb_musicxml_played_at(const tb_musicxml_playback *playback, double seconds);

/** @brief Find the first event that is struck at a time or after it, by halves.
 * @param playback Required, and filled by tb_musicxml_play().
 * @param seconds Seconds from the beginning.
 * @return Its position among the events, or their count when all are struck before. */
TB_API size_t tb_musicxml_find_event(const tb_musicxml_playback *playback, double seconds);

/**
 * @brief Name a result, for a log or a message: "invalid score", "unsupported".
 * @param result Any value; one that is no result is named "unknown result".
 * @return A string with static storage duration; never NULL.
 */
TB_API const char *tb_musicxml_result_name(tb_musicxml_result result);

/**
 * @brief Name a fault, for a log or a file: "unknown-element". A name never changes its meaning.
 * @param fault Any value; one that is no fault is named "unknown fault".
 * @return A string with static storage duration; never NULL.
 */
TB_API const char *tb_musicxml_fault_name(tb_musicxml_fault fault);

#endif
