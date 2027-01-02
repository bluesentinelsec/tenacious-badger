/** @file
 * @brief The instruments that come with the engine: guitars, a bass, drums, keys, synthesizers and
 * the chips of old machines.
 *
 * Each is a preset like any other, as JSON that is part of the library, so that a program has them
 * with no file beside it. They are a beginning: load one, change it, and save it as a program's
 * own. A program that calls nothing here carries none of them.
 *
 * @code
 * tb_instrument_types *types = tb_instrument_types_create(NULL);
 * tb_instrument_preset *guitar = NULL;
 * if (tb_instrument_catalog_load(types, "jazz-guitar", NULL, &guitar) != TB_INSTRUMENT_OK) { ... }
 * @endcode
 *
 * This is the productivity layer of presets. Beneath it, tb_instrument_preset_load() reads a file
 * of a program's own.
 *
 * @par Threading Thread-safe: every function here may be called from any thread. */
#ifndef TB_INSTRUMENT_CATALOG_H
#define TB_INSTRUMENT_CATALOG_H

#include "badger/instrument.h"

#include <stddef.h>
#include <stdint.h>

/** @brief The bytes that a name or a family of the catalog has room for, its zero included. */
#define TB_INSTRUMENT_CATALOG_NAME_SIZE 48

/** @brief An instrument of the catalog. */
typedef struct tb_instrument_catalog_entry
{
    char name[TB_INSTRUMENT_CATALOG_NAME_SIZE];   /**< What it is found by: `jazz-guitar`. */
    char family[TB_INSTRUMENT_CATALOG_NAME_SIZE]; /**< What it is listed under: `guitars`. */
    const char *text; /**< Its preset, as JSON that ends in a zero. It is part of the library. */
    size_t length;    /**< Its bytes, without that zero. */
} tb_instrument_catalog_entry;

/** @brief How many instruments the catalog has. @return The number. */
TB_API size_t tb_instrument_catalog_count(void);

/** @brief An instrument of the catalog, by its number. Those of a family are in a row.
 * @param index Below tb_instrument_catalog_count(). @return The instrument, by value. */
TB_API tb_instrument_catalog_entry tb_instrument_catalog_at(size_t index);

/** @brief Find an instrument by its name. @param name Required: `jazz-guitar`.
 * @param[out] index Which it is, when it is found; NULL for no matter.
 * @return Whether the catalog has it. */
TB_API bool tb_instrument_catalog_find(const char *name, size_t *index);

/** @brief The instrument of the catalog that is nearest to a program of General MIDI, as MIDI files
 * and scores ask for them. @param program 0 to 127, as it is sent: 0 is a piano, and 32 a bass.
 * @return Its name: static, never NULL; `piano` for a number that is none. Drums are not a program
 * but a channel, and are `jazz-drums`. */
TB_API const char *tb_instrument_catalog_of_program(uint32_t program);

/** @brief Make a preset of an instrument of the catalog, to play or to change.
 * @param types Required: the kinds of instruments there are, with the engine's own among them.
 * @param name Required: `jazz-guitar`.
 * @param allocator As tb_instrument_preset_create().
 * @param[out] preset Required. The caller's on success, which tb_instrument_preset_destroy()
 * ends; NULL otherwise.
 * @return #TB_INSTRUMENT_OK, or #TB_INSTRUMENT_NOT_FOUND where the catalog has none of the
 * name, or `types` has none of a type that it is made with. */
TB_API tb_instrument_result tb_instrument_catalog_load(const tb_instrument_types *types,
                                                       const char *name,
                                                       const tb_allocator *allocator,
                                                       tb_instrument_preset **preset);

#endif
