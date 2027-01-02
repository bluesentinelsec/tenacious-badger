/** @file midi_file.h
 * @brief Standard MIDI Files, read as sequences (badger/sequence.h) and written from them.
 *
 * @code
 * tb_sequence *piece = NULL;
 * tb_sound_file_error error = TB_ZERO;
 * if (tb_midi_file_read(bytes, length, NULL, &piece, &error) != TB_SEQUENCE_OK)
 * {
 *     // error.message says what is wrong
 * }
 * @endcode
 *
 * **Reading.** Files of format 0 and 1 are read. Each channel of each of their tracks becomes a
 * track. Times stay exact. The volume, expression, modulation, pedal, pressure, pitch wheel and
 * program become changes of those kinds; any other controller becomes a parameter named `cc74`
 * after its number, from 0 to 1, for a program to bind or to leave. A program's number is that of
 * an instrument; on the channel of drums it is 128 more.
 *
 * **Writing.** A sequence is written as it is performed: its parts in their order, its swing in the
 * times of its notes. MIDI has no place for some of what a sequence holds: which articulation, the
 * part of a pitch between two keys, and parameters with other names than `cc0` to `cc119`. What was
 * left out is counted.
 *
 * @par Threading
 * Thread-safe, for sequences and streams that no other thread uses.
 */
#ifndef TB_MIDI_FILE_H
#define TB_MIDI_FILE_H

#include "badger/allocator.h"
#include "badger/api.h"
#include "badger/sequence.h"
#include "badger/sound_parameter.h"
#include "badger/stream.h"

#include <stddef.h>

/** @brief What is added to the number of a program on the channel of drums. */
#define TB_MIDI_FILE_DRUMS 128u

/** @brief Read a file. Nothing is made of one with anything wrong in it.
 * @param bytes The file; NULL with 0 of them. @param length How many.
 * @param allocator As tb_sequence_create(). @param[out] sequence Required: the caller's on success,
 * for tb_sequence_destroy(); NULL otherwise. @param[out] error What is wrong, and at which byte, in
 * its message; its line is 0. NULL for no matter.
 * @return OK; MALFORMED; UNSUPPORTED for a file of format 2, whose tracks are pieces of their own;
 * or TOO_LARGE. */
TB_API tb_sequence_result tb_midi_file_read(const void *bytes, size_t length,
                                            const tb_allocator *allocator, tb_sequence **sequence,
                                            tb_sound_file_error *error);

/** @brief Write a file of format 1. @param sequence Required. @param sink Required: where to.
 * @param[out] lost How many notes, changes and parts of them MIDI has no place for; NULL for no
 * matter.
 * @return OK; TOO_LARGE for a piece too long for a file's numbers; or OUTPUT_FAILED. */
TB_API tb_sequence_result tb_midi_file_write(const tb_sequence *sequence, tb_stream *sink,
                                             size_t *lost);

#endif
