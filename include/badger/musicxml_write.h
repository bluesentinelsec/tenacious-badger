/** @file musicxml_write.h
 * @brief Scores written as MusicXML 4.0: one that was read, or one that a
 * program has made or changed.
 *
 * Two ways out, and both write `.musicxml` or `.mxl`:
 *
 * - **A score that was read** is written back whole by tb_musicxml_write():
 *   everything its file said, its layout and what this engine does not know of
 *   included.
 * - **A draft** (#tb_musicxml_draft) is a score as arrays that a program owns:
 *   the notes, keys, chords and marks that badger/musicxml.h reads, in the same
 *   structures. Fill one in, or take a score's with tb_musicxml_draft_of() and
 *   change it, and write it with tb_musicxml_write_draft().
 *
 * @code
 * tb_musicxml_draft draft = TB_ZERO;
 * tb_musicxml_draft_of(score, arena, &draft);
 * draft.parts[0].notes[0].octave++;
 * tb_musicxml_write_draft(&draft, TB_MUSICXML_FILE_PLAIN, &file, &error);
 * @endcode
 *
 * Notation is written from notation. What only sounds, as MIDI or a recording,
 * has no spelling, voices or measures to write, and is not guessed at here.
 *
 * @par Threading
 * Thread-safe: calls share nothing but the score or the draft, which they
 * read. The stream and the arena are the caller's.
 * @par Errors
 * Running out of memory ends the process, as allocation does.
 */
#ifndef TB_MUSICXML_WRITE_H
#define TB_MUSICXML_WRITE_H

#include "badger/musicxml.h"
#include "badger/stream.h"

/** @brief What kind of file a score is written as. */
typedef enum tb_musicxml_file
{
    TB_MUSICXML_FILE_PLAIN,     /**< `.musicxml`: text, indented, for people and for git. */
    TB_MUSICXML_FILE_COMPRESSED /**< `.mxl`: the same in an archive, a tenth of the size. */
} tb_musicxml_file;

/**
 * @brief Write a score that was read, as its file had it.
 * @param score Required.
 * @param file Which kind of file.
 * @param sink Required open stream that can write; borrowed for the call.
 * @return OK; OUTPUT_FAILED when the sink refused any of it.
 */
TB_API tb_musicxml_result tb_musicxml_write(const tb_musicxml_score *score, tb_musicxml_file file,
                                            tb_stream *sink);

/**
 * @brief The music of one part, as a program has it.
 *
 * Each array is that of the function of its name, tb_musicxml_notes() for
 * `notes`, and may be NULL where its count is 0. What places a thing in time is
 * its `onset` and its `measure`; what joins things (the note of a sign, the
 * ends of a slur) is a position in `notes`.
 *
 * **The zero of a field is its usual value**: a note of zeros is in voice 1 on
 * staff 1, plays as long as its `duration` and is drawn as that is, outside
 * any tuplet. A fraction of 0/0 is 0.
 *
 * What another field says already is not read: a note's `sounding`, `offset`,
 * `tied_to` and `tied_from`; a key's `alters` where it is traditional; a
 * chord's `length` and `tones`.
 */
typedef struct tb_musicxml_draft_part
{
    tb_text id;                          /**< Its ID; `P1` and so on where it is empty. */
    tb_text name;                        /**< Its name. */
    tb_text abbreviation;                /**< What later systems call it, or empty. */
    tb_musicxml_instrument *instruments; /**< What plays it. One without an ID is given one. */
    size_t instrument_count;             /**< How many. */
    /** In the order of their measures and, in each, of time. A chord's first note comes before
     * those that `is_chord`, and a grace note before the note it leads to. */
    tb_musicxml_note *notes;
    size_t note_count;         /**< How many. */
    tb_musicxml_span *slurs;   /**< Slurs. */
    size_t slur_count;         /**< How many. */
    tb_musicxml_span *tuplets; /**< The brackets of tuplets. The notes have their ratios. */
    size_t tuplet_count;       /**< How many. */
    tb_musicxml_sign *signs;   /**< Articulations, ornaments and the like. */
    size_t sign_count;         /**< How many. */
    tb_musicxml_lyric *lyrics; /**< What is sung. */
    size_t lyric_count;        /**< How many. */
    tb_musicxml_key *keys;     /**< Key signatures. */
    size_t key_count;          /**< How many. */
    tb_musicxml_time *times;   /**< Time signatures. */
    size_t time_count;         /**< How many. */
    tb_musicxml_clef *clefs;   /**< Clefs. */
    size_t clef_count;         /**< How many. */
    tb_musicxml_transposition *transpositions; /**< From what is written to what sounds. */
    size_t transposition_count;                /**< How many. */
    tb_musicxml_chord *chords;                 /**< Chord symbols. */
    size_t chord_count;                        /**< How many. */
    tb_musicxml_mark *marks;                   /**< Repeats, tempos, dynamics, words. */
    size_t mark_count;                         /**< How many. */
} tb_musicxml_draft_part;

/**
 * @brief A score that a program owns and may change: what tb_musicxml_write_draft() writes.
 *
 * Zero-initialize it. Its arrays and its texts are borrowed, and must last
 * until it is written.
 *
 * **Fields are always what is written.** A `node` is looked at, in `source`,
 * only for what no field says: a note's beams and stem, where a sign is put,
 * the steps of a bend, a time signature of several fractions. In a draft
 * without a `source`, nodes are not looked at, and what cannot be without its
 * node (a `bend`, a `non-arpeggiate`, a metronome mark of two notes) is refused.
 * A time signature whose `fraction_count` is above 1 is its node's: set that to 1
 * to change it.
 */
typedef struct tb_musicxml_draft
{
    /** What the score says of itself. `title` is written where neither a work nor a movement has
     * one; `version` and `is_timewise` are not looked at. */
    tb_musicxml_info info;
    tb_musicxml_draft_part *parts; /**< Its parts, one at the least. */
    size_t part_count;             /**< How many. */
    /** The measures, which all parts share: a number (its position where it is empty), whether it
     * is implicit, when it starts and how long it is. Each starts where the one before it ends. */
    tb_musicxml_measure *measures;
    size_t measure_count;          /**< How many; one at the least. */
    tb_musicxml_group *groups;     /**< Groups of parts, an outer before an inner. */
    size_t group_count;            /**< How many. */
    const tb_xml_document *source; /**< What the nodes are of, or NULL. */
} tb_musicxml_draft;

/**
 * @brief Take a score as a draft, to change it.
 * @param score Required; the draft borrows its texts and its document.
 * @param arena Required; where the draft's arrays are made, valid until it is reset or destroyed.
 * @param[out] draft Required; the draft, whose arrays are the arena's and the caller's to change.
 */
TB_API void tb_musicxml_draft_of(const tb_musicxml_score *score, tb_arena *arena,
                                 tb_musicxml_draft *draft);

/**
 * @brief Write a draft as a score.
 *
 * It is read again before any of it is passed on, so that whatever is written
 * is a score that holds to the schema and that tb_musicxml_read() takes. What
 * no array of the draft has is left out: the page's layout, figured bass, a
 * plain barline's look. tb_musicxml_write() keeps them.
 * @param draft Required.
 * @param file Which kind of file.
 * @param sink Required open stream that can write; borrowed for the call.
 * @param[out] error Optional; what is wrong: in the draft, or in the text that was made of it,
 * which the line and the column are then of.
 * @return OK; INVALID, with nothing written, for a draft that is no score; TOO_LARGE for times
 * that no divisions of a quarter note hold; OUTPUT_FAILED when the sink refused any of it.
 */
TB_API tb_musicxml_result tb_musicxml_write_draft(const tb_musicxml_draft *draft,
                                                  tb_musicxml_file file, tb_stream *sink,
                                                  tb_musicxml_error *error);

#endif
