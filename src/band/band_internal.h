/* Private to the band: its parts, and what its two threads share. */
#ifndef TB_BAND_INTERNAL_H
#define TB_BAND_INTERNAL_H

#include "badger/band.h"
#include "badger/dsp.h"
#include "badger/platform.h"

#include "../core/blocks.h"

/* The most frames that are rendered at once. */
#define TB_BAND_STEP ((size_t)256)
#define TB_BAND_QUEUE ((size_t)256) /* A power of two. */
/* The most events of one block that were played live, and the most given to an instrument at once.
 */
#define TB_BAND_MOST_LIVE ((size_t)1024)
#define TB_BAND_MOST_GIVEN ((size_t)512)
#define TB_BAND_MOST_NAMES ((size_t)4096)

/* Numbers of notes, kept apart by who plays them: a piece has those without either bit. */
#define TB_BAND_SENT_NOTE 0x80000000u
#define TB_BAND_MIDI_NOTE 0xC0000000u

typedef struct tb_band_player
{
    uint32_t number;
    tb_instrument *instrument;
} tb_band_player;

typedef struct tb_band_part
{
    char name[TB_BAND_NAME_SIZE];

    /* The controlling thread adds a player and then counts it. */
    tb_band_player players[TB_BAND_MOST_INSTRUMENTS];
    tb_platform_atomic_size player_count;
    tb_platform_atomic_u32 gain; /* The bits of floats. */
    tb_platform_atomic_u32 pan;

    /* What it listens to. The map is written only while the input is NULL and no block uses it. */
    tb_platform_atomic_pointer input;
    tb_midi_map *map;
    tb_platform_atomic_u32 lets_go;

    /* The rendering thread's. */
    size_t playing; /* Of the players. */
    tb_ramp sides[2];
    float left[TB_BAND_STEP];
    float right[TB_BAND_STEP];
} tb_band_part;

typedef struct tb_band_sent
{
    size_t part;
    tb_music_event event;
} tb_band_sent;

struct tb_band
{
    tb_blocks blocks;
    float rate;
    tb_instrument_types *types;
    bool owns_types;

    /* The controlling thread adds and then counts. */
    tb_band_part *parts[TB_BAND_MOST_PARTS];
    tb_platform_atomic_size part_count;
    /* The names of parameters that pieces move, which their events number. They are never taken
     * out, so that a piece that still plays finds its own. */
    char *names[TB_BAND_MOST_NAMES];
    size_t name_count;

    tb_platform_atomic_pointer sequencer;
    tb_platform_atomic_pointer rack;
    tb_band_sent sent_events[TB_BAND_QUEUE];
    tb_platform_atomic_size sent;
    tb_platform_atomic_size taken;
    tb_platform_atomic_size dropped;
    tb_platform_atomic_size missing;
    tb_platform_atomic_u32 rendering;

    /* The rendering thread's. */
    tb_music_event live[TB_BAND_MOST_LIVE];
    tb_music_event given[TB_BAND_MOST_GIVEN];
    size_t given_count;
    float left[TB_BAND_STEP];
    float right[TB_BAND_STEP];
    tb_sound_in inputs[TB_BAND_MOST_PARTS];
    tb_sound_out outputs[TB_SOUND_GRAPH_MOST_NODES];
};

static inline uint32_t tb_band_bits(float value)
{
    union {
        float value;
        uint32_t bits;
    } both;
    both.value = value;
    return both.bits;
}

static inline float tb_band_value(uint32_t bits)
{
    union {
        uint32_t bits;
        float value;
    } both;
    both.bits = bits;
    return both.value;
}

/* The gains of the two sides of a part. */
void tb_band_sides(const tb_band_part *part, float sides[2]);

#endif
