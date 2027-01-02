/** @file sound_parameter.h
 * @brief What can be set of an instrument or an effect: its name, its unit, its range and what it
 * is when nobody sets it.
 *
 * A kind of instrument (badger/instrument.h) or of effect describes its parameters as a table of
 * these. Files name them, an editor draws a control for each, and a sequence moves them, all from
 * the one table. A value is a float whatever it means: a choice is its number, and a switch 0 or 1.
 *
 * @par Threading Thread-safe: tables do not change.
 */
#ifndef TB_SOUND_PARAMETER_H
#define TB_SOUND_PARAMETER_H

#include "badger/api.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief What a parameter's number counts. */
typedef enum tb_sound_unit
{
    TB_SOUND_UNIT_NONE,      /**< A share or a factor. */
    TB_SOUND_UNIT_HERTZ,     /**< Times a second; an editor shows it by octaves. */
    TB_SOUND_UNIT_SECONDS,   /**< Time. */
    TB_SOUND_UNIT_DECIBELS,  /**< A level. */
    TB_SOUND_UNIT_SEMITONES, /**< An interval. */
    TB_SOUND_UNIT_CENTS,     /**< Hundredths of a semitone. */
    TB_SOUND_UNIT_COUNT,     /**< A whole number. */
    TB_SOUND_UNIT_SWITCH,    /**< 0 for off and 1 for on. */
    TB_SOUND_UNIT_CHOICE     /**< The number of one of its choices. */
} tb_sound_unit;

/** @brief One parameter. Its strings are borrowed for as long as the table is used. */
typedef struct tb_sound_parameter
{
    const char *name;   /**< What files call it: `a-z 0-9 _`. Required, and unique in its table. */
    tb_sound_unit unit; /**< What it counts. */
    float minimum;      /**< The least it is. */
    float maximum;      /**< The most. */
    float normal;       /**< What it is unless it is set. */
    bool fixed; /**< It is read when an instrument is made, and cannot move while it plays. */
    const char *const *choices; /**< Of a choice: a name for each number from 0 to `maximum`. */
    const char *doc;            /**< A sentence for people. */
} tb_sound_parameter;

/** @brief Find a parameter by its name. @param parameters A table. @param count Its rows.
 * @param name Required. @param length Bytes of it. @return Its row, or `count` for none. */
TB_API size_t tb_sound_parameter_find(const tb_sound_parameter *parameters, size_t count,
                                      const char *name, size_t length);

/** @brief The nearest value that a parameter takes: in its range, and whole where it counts.
 * @param parameter Required. @param value Any number; what is no number is what it is unless set.
 * @return The value. */
TB_API float tb_sound_parameter_keep(const tb_sound_parameter *parameter, float value);

/** @brief The number of a choice. @param parameter Required. @param name Required.
 * @param length Bytes of it. @param[out] value Required; written when there is one.
 * @return false when it has no such choice, as one that is not a choice has none. */
TB_API bool tb_sound_parameter_choice(const tb_sound_parameter *parameter, const char *name,
                                      size_t length, float *value);

/** @brief What to write after a value. @param unit A unit.
 * @return `"Hz"`, `"s"`, `"dB"`, `"st"`, `"ct"`, or "" for the others; static, never NULL. */
TB_API const char *tb_sound_unit_name(tb_sound_unit unit);

/** @name Files
 * Instruments and effects are kept in files that outlive the code that wrote them.
 * @{ */

/** @brief Where a file is wrong, and how. */
typedef struct tb_sound_file_error
{
    size_t line; /**< In the text, from 1; 0 of a file that is not text, and when none is wrong. */
    size_t column;     /**< Byte in the line, from 1. */
    char where[96];    /**< As `layers[2].parameters.cutoff`; "" for the whole. */
    char message[192]; /**< What is wrong and what was expected. */
} tb_sound_file_error;

/** @brief The names and values of a file written for an older version of a type, which its type
 * changes into the next version's. */
typedef struct tb_sound_values tb_sound_values;

/** @brief Bring the values of a version of a type to the next one.
 * @param from The version they are of. @param values To change.
 * @return false when they cannot be. */
typedef bool tb_sound_migrate(uint32_t from, tb_sound_values *values);

/** @brief Read a value of an older file. @param values Required. @param name Required.
 * @param[out] value Written when it is there. @return false when it is not. */
TB_API bool tb_sound_values_get(const tb_sound_values *values, const char *name, float *value);

/** @brief Set a value, adding it if it is not there. @param values Required. @param name Required.
 * @param value It. @return false when there is no room for one more, or the name is not one. */
TB_API bool tb_sound_values_set(tb_sound_values *values, const char *name, float value);

/** @brief Take a value out. @param values Required. @param name Required.
 * @return false when it is not there. */
TB_API bool tb_sound_values_remove(tb_sound_values *values, const char *name);
/** @} */

#endif
