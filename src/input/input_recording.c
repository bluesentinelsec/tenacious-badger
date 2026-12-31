/* A recording in a file, and what tells whether it fits an input.
 *
 * The file is little-endian, whatever the machine:
 *
 *   "TBIR"            4 bytes
 *   version           u32
 *   players           u32
 *   definitions       u64   the input's fingerprint
 *   tick seconds      f64   the ticks' one length, or 0
 *   ticks             u64
 *   keys              u64   in all the ticks
 *   each tick:        seconds f64, the settings it used (27 bytes), keys u32
 *   each key:         player u8, key u16, value 3 x f32
 *   checksum          u32   CRC-32 of every byte before it */
#include "input_internal.h"

#include "badger/assert.h"
#include "badger/checksum.h"
#include "badger/memory.h"
#include "badger/size.h"
#include "badger/str.h"
#include "badger/stream.h"

#include <math.h>
#include <string.h>

#define TB_INPUT_RECORDING_MAGIC "TBIR"
#define TB_INPUT_RECORDING_MAGIC_BYTES 4u
#define TB_INPUT_RECORDING_HEADER_BYTES 44u
#define TB_INPUT_RECORDING_TICK_BYTES 39u
#define TB_INPUT_RECORDING_KEY_BYTES 15u
#define TB_INPUT_RECORDING_CHECKSUM_BYTES 4u

/* The most ticks, and the most keys, a file holds: days of play, and a
 * bound on what a damaged count can ask memory for. */
#define TB_INPUT_RECORDING_MOST_TICKS ((uint64_t)1 << 26)
#define TB_INPUT_RECORDING_MOST_KEYS ((uint64_t)1 << 28)

static const char *const tb_input_recording_result_names[] = {"ok",
                                                              "invalid argument",
                                                              "out of memory",
                                                              "too large",
                                                              "unsupported version",
                                                              "truncated",
                                                              "corrupt",
                                                              "input failed",
                                                              "output failed",
                                                              "players differ",
                                                              "definitions differ",
                                                              "tick differs"};

const char *tb_input_recording_result_name(tb_input_recording_result result)
{
    const size_t count =
        sizeof(tb_input_recording_result_names) / sizeof(tb_input_recording_result_names[0]);

    if ((size_t)result >= count)
    {
        return "unknown result";
    }
    return tb_input_recording_result_names[result];
}

/* ---------------------------------------------------------------------------
 * The fingerprint: FNV-1a over what the keys mean.
 * ------------------------------------------------------------------------- */

#define TB_INPUT_FINGERPRINT_BASIS 0xcbf29ce484222325u
#define TB_INPUT_FINGERPRINT_PRIME 0x100000001b3u

static void tb_input_fingerprint_bytes(uint64_t *hash, const void *bytes, size_t length)
{
    const uint8_t *const from = (const uint8_t *)bytes;

    for (size_t index = 0; index < length; index++)
    {
        *hash = (*hash ^ from[index]) * TB_INPUT_FINGERPRINT_PRIME;
    }
}

/* A number, a byte at a time from its lowest, so that every machine hashes
 * it alike. */
static void tb_input_fingerprint_number(uint64_t *hash, uint64_t number)
{
    for (size_t index = 0; index < sizeof(number); index++)
    {
        const uint8_t byte = (uint8_t)(number >> (index * 8u));

        tb_input_fingerprint_bytes(hash, &byte, 1);
    }
}

static void tb_input_fingerprint_name(uint64_t *hash, const char *name)
{
    const size_t length = tb_str_length(name);

    tb_input_fingerprint_number(hash, length);
    tb_input_fingerprint_bytes(hash, name, length);
}

uint64_t tb_input_fingerprint(const tb_input *input)
{
    uint64_t hash = TB_INPUT_FINGERPRINT_BASIS;

    TB_ASSERT(input != NULL);
    const size_t action_count = tb_input_action_count(input);
    const size_t context_count = tb_input_context_count(input);
    const size_t player_count = tb_input_player_count(input);

    tb_input_fingerprint_number(&hash, action_count);
    for (size_t index = 0; index < action_count; index++)
    {
        const tb_input_action action = tb_input_action_at(input, index);

        tb_input_fingerprint_name(&hash, tb_input_action_name(input, action));
        tb_input_fingerprint_number(&hash, (uint64_t)tb_input_action_type(input, action));
    }
    tb_input_fingerprint_number(&hash, context_count);
    for (size_t index = 0; index < context_count; index++)
    {
        const tb_input_context context = tb_input_context_at(input, index);
        const size_t mapping_count = tb_input_context_mapping_count(input, context);

        tb_input_fingerprint_name(&hash, tb_input_context_name(input, context));
        tb_input_fingerprint_number(&hash, mapping_count);
        for (size_t mapping = 0; mapping < mapping_count; mapping++)
        {
            tb_input_mapping_info info = TB_ZERO;

            tb_input_context_mapping_at(input, context, mapping, &info);
            tb_input_fingerprint_number(&hash, info.action.id);
            tb_input_fingerprint_number(&hash, (uint64_t)info.key);
            tb_input_fingerprint_number(&hash, info.pass_through ? 1u : 0u);
            /* Each player's own key for it, which a rebind changes. */
            for (size_t player = 0; player < player_count; player++)
            {
                const tb_input_key bound =
                    tb_input_binding_key(tb_input_player_of(input, player), context, mapping);

                tb_input_fingerprint_number(&hash, (uint64_t)bound);
            }
        }
    }
    return hash;
}

/* ---------------------------------------------------------------------------
 * What a recording was made with.
 * ------------------------------------------------------------------------- */

void tb_input_recording_info_of(const tb_input_recording *recording, tb_input_recording_info *info)
{
    TB_ASSERT(recording != NULL && info != NULL);
    *info = TB_LITERAL(tb_input_recording_info){.tick_count = recording->tick_count,
                                                .player_count = recording->player_count,
                                                .definitions = recording->definitions};
    if (recording->tick_count == 0)
    {
        return;
    }
    info->tick_seconds = recording->ticks[0].seconds;
    for (size_t tick = 1; tick < recording->tick_count; tick++)
    {
        if (recording->ticks[tick].seconds != info->tick_seconds)
        {
            info->tick_seconds = 0.0;
            return;
        }
    }
}

tb_input_recording_result tb_input_recording_check(const tb_input_recording *recording,
                                                   const tb_input *input, double tick_seconds)
{
    tb_input_recording_info info = {0};

    TB_ASSERT(input != NULL);
    tb_input_recording_info_of(recording, &info);
    if (info.player_count != tb_input_player_count(input))
    {
        return TB_INPUT_RECORDING_PLAYERS_DIFFER;
    }
    if (info.definitions != tb_input_fingerprint(input))
    {
        return TB_INPUT_RECORDING_DEFINITIONS_DIFFER;
    }
    if (tick_seconds > 0.0 && info.tick_count > 0 && info.tick_seconds != tick_seconds)
    {
        return TB_INPUT_RECORDING_TICK_DIFFERS;
    }
    return TB_INPUT_RECORDING_OK;
}

/* ---------------------------------------------------------------------------
 * Bytes, little-endian.
 * ------------------------------------------------------------------------- */

static uint8_t *tb_input_bytes_put_u8(uint8_t *to, uint8_t value)
{
    to[0] = value;
    return to + 1;
}

static uint8_t *tb_input_bytes_put_u16(uint8_t *to, uint16_t value)
{
    to[0] = (uint8_t)(value & 0xffu);
    to[1] = (uint8_t)(value >> 8u);
    return to + 2;
}

static uint8_t *tb_input_bytes_put_u32(uint8_t *to, uint32_t value)
{
    for (size_t index = 0; index < 4; index++)
    {
        to[index] = (uint8_t)(value >> (index * 8u));
    }
    return to + 4;
}

static uint8_t *tb_input_bytes_put_u64(uint8_t *to, uint64_t value)
{
    for (size_t index = 0; index < 8; index++)
    {
        to[index] = (uint8_t)(value >> (index * 8u));
    }
    return to + 8;
}

static uint8_t *tb_input_bytes_put_f32(uint8_t *to, float value)
{
    uint32_t bits = 0;

    memcpy(&bits, &value, sizeof(bits));
    return tb_input_bytes_put_u32(to, bits);
}

static uint8_t *tb_input_bytes_put_f64(uint8_t *to, double value)
{
    uint64_t bits = 0;

    memcpy(&bits, &value, sizeof(bits));
    return tb_input_bytes_put_u64(to, bits);
}

static const uint8_t *tb_input_bytes_get_u8(const uint8_t *from, uint8_t *value)
{
    *value = from[0];
    return from + 1;
}

static const uint8_t *tb_input_bytes_get_u16(const uint8_t *from, uint16_t *value)
{
    *value = (uint16_t)((uint16_t)from[0] | (uint16_t)((uint16_t)from[1] << 8u));
    return from + 2;
}

static const uint8_t *tb_input_bytes_get_u32(const uint8_t *from, uint32_t *value)
{
    uint32_t read = 0;

    for (size_t index = 0; index < 4; index++)
    {
        read |= (uint32_t)from[index] << (index * 8u);
    }
    *value = read;
    return from + 4;
}

static const uint8_t *tb_input_bytes_get_u64(const uint8_t *from, uint64_t *value)
{
    uint64_t read = 0;

    for (size_t index = 0; index < 8; index++)
    {
        read |= (uint64_t)from[index] << (index * 8u);
    }
    *value = read;
    return from + 8;
}

static const uint8_t *tb_input_bytes_get_f32(const uint8_t *from, float *value)
{
    uint32_t bits = 0;
    const uint8_t *const next = tb_input_bytes_get_u32(from, &bits);

    memcpy(value, &bits, sizeof(bits));
    return next;
}

static const uint8_t *tb_input_bytes_get_f64(const uint8_t *from, double *value)
{
    uint64_t bits = 0;
    const uint8_t *const next = tb_input_bytes_get_u64(from, &bits);

    memcpy(value, &bits, sizeof(bits));
    return next;
}

static uint8_t *tb_input_bytes_put_settings(uint8_t *to, const tb_input_settings *settings)
{
    to = tb_input_bytes_put_f32(to, settings->mouse_sensitivity);
    to = tb_input_bytes_put_u8(to, settings->mouse_invert_y ? 1u : 0u);
    to = tb_input_bytes_put_u8(to, settings->mouse_smoothing ? 1u : 0u);
    to = tb_input_bytes_put_f32(to, settings->gamepad_horizontal_sensitivity);
    to = tb_input_bytes_put_f32(to, settings->gamepad_vertical_sensitivity);
    to = tb_input_bytes_put_u8(to, settings->gamepad_invert_y ? 1u : 0u);
    to = tb_input_bytes_put_f32(to, settings->gamepad_left_dead_zone);
    to = tb_input_bytes_put_f32(to, settings->gamepad_right_dead_zone);
    return tb_input_bytes_put_f32(to, settings->touch_sensitivity);
}

static const uint8_t *tb_input_bytes_get_settings(const uint8_t *from, tb_input_settings *settings)
{
    uint8_t mouse_invert = 0;
    uint8_t mouse_smoothing = 0;
    uint8_t gamepad_invert = 0;

    from = tb_input_bytes_get_f32(from, &settings->mouse_sensitivity);
    from = tb_input_bytes_get_u8(from, &mouse_invert);
    from = tb_input_bytes_get_u8(from, &mouse_smoothing);
    from = tb_input_bytes_get_f32(from, &settings->gamepad_horizontal_sensitivity);
    from = tb_input_bytes_get_f32(from, &settings->gamepad_vertical_sensitivity);
    from = tb_input_bytes_get_u8(from, &gamepad_invert);
    from = tb_input_bytes_get_f32(from, &settings->gamepad_left_dead_zone);
    from = tb_input_bytes_get_f32(from, &settings->gamepad_right_dead_zone);
    from = tb_input_bytes_get_f32(from, &settings->touch_sensitivity);
    settings->mouse_invert_y = mouse_invert != 0;
    settings->mouse_smoothing = mouse_smoothing != 0;
    settings->gamepad_invert_y = gamepad_invert != 0;
    return from;
}

static bool tb_input_settings_finite(const tb_input_settings *settings)
{
    return isfinite(settings->mouse_sensitivity) &&
           isfinite(settings->gamepad_horizontal_sensitivity) &&
           isfinite(settings->gamepad_vertical_sensitivity) &&
           isfinite(settings->gamepad_left_dead_zone) &&
           isfinite(settings->gamepad_right_dead_zone) && isfinite(settings->touch_sensitivity);
}

/* The bytes of a file's ticks, keys and checksum. False when they are more
 * than a size holds. */
static bool tb_input_recording_body_bytes(uint64_t ticks, uint64_t keys, size_t *bytes)
{
    size_t tick_bytes = 0;
    size_t key_bytes = 0;
    size_t sum = 0;

    if (ticks > TB_INPUT_RECORDING_MOST_TICKS || keys > TB_INPUT_RECORDING_MOST_KEYS)
    {
        return false;
    }
    return tb_size_multiply((size_t)ticks, TB_INPUT_RECORDING_TICK_BYTES, &tick_bytes) &&
           tb_size_multiply((size_t)keys, TB_INPUT_RECORDING_KEY_BYTES, &key_bytes) &&
           tb_size_add(tick_bytes, key_bytes, &sum) &&
           tb_size_add(sum, TB_INPUT_RECORDING_CHECKSUM_BYTES, bytes);
}

/* ---------------------------------------------------------------------------
 * Saving.
 * ------------------------------------------------------------------------- */

tb_input_recording_result tb_input_recording_save(const tb_input_recording *recording,
                                                  struct tb_stream *sink)
{
    tb_input_recording_info info = {0};
    size_t body = 0;
    size_t total = 0;

    TB_ASSERT(sink != NULL);
    tb_input_recording_info_of(recording, &info);
    if (recording->player_count > UINT32_MAX ||
        !tb_input_recording_body_bytes(recording->tick_count, recording->event_count, &body) ||
        !tb_size_add(body, TB_INPUT_RECORDING_HEADER_BYTES, &total))
    {
        return TB_INPUT_RECORDING_TOO_LARGE;
    }
    uint8_t *const bytes = (uint8_t *)tb_try_malloc(total);
    if (bytes == NULL)
    {
        return TB_INPUT_RECORDING_NO_MEMORY;
    }
    uint8_t *to = bytes;

    memcpy(to, TB_INPUT_RECORDING_MAGIC, TB_INPUT_RECORDING_MAGIC_BYTES);
    to += TB_INPUT_RECORDING_MAGIC_BYTES;
    to = tb_input_bytes_put_u32(to, TB_INPUT_RECORDING_VERSION);
    to = tb_input_bytes_put_u32(to, (uint32_t)recording->player_count);
    to = tb_input_bytes_put_u64(to, recording->definitions);
    to = tb_input_bytes_put_f64(to, info.tick_seconds);
    to = tb_input_bytes_put_u64(to, recording->tick_count);
    to = tb_input_bytes_put_u64(to, recording->event_count);
    for (size_t tick = 0; tick < recording->tick_count; tick++)
    {
        const tb_input_recorded_tick *const recorded = &recording->ticks[tick];

        to = tb_input_bytes_put_f64(to, recorded->seconds);
        to = tb_input_bytes_put_settings(to, &recorded->settings);
        to = tb_input_bytes_put_u32(to, (uint32_t)recorded->count);
    }
    for (size_t index = 0; index < recording->event_count; index++)
    {
        const tb_input_fed *const fed = &recording->events[index];

        to = tb_input_bytes_put_u8(to, (uint8_t)fed->player);
        to = tb_input_bytes_put_u16(to, (uint16_t)fed->key);
        to = tb_input_bytes_put_f32(to, fed->value.x);
        to = tb_input_bytes_put_f32(to, fed->value.y);
        to = tb_input_bytes_put_f32(to, fed->value.z);
    }
    to = tb_input_bytes_put_u32(to, tb_crc32(bytes, (size_t)(to - bytes)));
    TB_ASSERT((size_t)(to - bytes) == total);
    const tb_stream_result written = tb_stream_write_all(sink, bytes, total);
    tb_free(bytes);
    return written == TB_STREAM_OK ? TB_INPUT_RECORDING_OK : TB_INPUT_RECORDING_OUTPUT_FAILED;
}

/* ---------------------------------------------------------------------------
 * Loading.
 * ------------------------------------------------------------------------- */

/* Read exactly, or say whether the stream ended or failed. */
static tb_input_recording_result tb_input_recording_read(struct tb_stream *source, void *bytes,
                                                         size_t length)
{
    const tb_stream_result read = tb_stream_read_exact(source, bytes, length);

    if (read == TB_STREAM_OK)
    {
        return TB_INPUT_RECORDING_OK;
    }
    return read == TB_STREAM_END ? TB_INPUT_RECORDING_TRUNCATED : TB_INPUT_RECORDING_INPUT_FAILED;
}

/* Fill a recording from a file's ticks and keys, which the checksum has
 * passed; values no recording has still refuse it. */
static bool tb_input_recording_parse(tb_input_recording *recording, const uint8_t *from)
{
    size_t first = 0;

    for (size_t tick = 0; tick < recording->tick_count; tick++)
    {
        tb_input_recorded_tick *const recorded = &recording->ticks[tick];
        uint32_t count = 0;

        from = tb_input_bytes_get_f64(from, &recorded->seconds);
        from = tb_input_bytes_get_settings(from, &recorded->settings);
        from = tb_input_bytes_get_u32(from, &count);
        if (!isfinite(recorded->seconds) || recorded->seconds < 0.0 ||
            !tb_input_settings_finite(&recorded->settings) ||
            count > recording->event_count - first)
        {
            return false;
        }
        recorded->first = first;
        recorded->count = count;
        first += count;
    }
    if (first != recording->event_count)
    {
        return false;
    }
    for (size_t index = 0; index < recording->event_count; index++)
    {
        tb_input_fed *const fed = &recording->events[index];
        uint8_t player = 0;
        uint16_t key = 0;

        from = tb_input_bytes_get_u8(from, &player);
        from = tb_input_bytes_get_u16(from, &key);
        from = tb_input_bytes_get_f32(from, &fed->value.x);
        from = tb_input_bytes_get_f32(from, &fed->value.y);
        from = tb_input_bytes_get_f32(from, &fed->value.z);
        if (player >= recording->player_count || key == (uint16_t)TB_INPUT_KEY_NONE ||
            key >= (uint16_t)TB_INPUT_KEY_COUNT || !isfinite(fed->value.x) ||
            !isfinite(fed->value.y) || !isfinite(fed->value.z))
        {
            return false;
        }
        fed->player = player;
        fed->key = (tb_input_key)key;
    }
    return true;
}

tb_input_recording_result tb_input_recording_load(struct tb_stream *source,
                                                  tb_input_recording **recording)
{
    uint32_t computed = 0;
    uint8_t header[TB_INPUT_RECORDING_HEADER_BYTES] = {0};
    const uint8_t *from = header + TB_INPUT_RECORDING_MAGIC_BYTES;
    uint32_t version = 0;
    uint32_t players = 0;
    uint64_t definitions = 0;
    uint64_t ticks = 0;
    uint64_t keys = 0;
    double tick_seconds = 0.0;
    size_t body_bytes = 0;
    uint32_t checksum = 0;
    uint8_t *body = NULL;
    tb_input_recording *made = NULL;
    tb_input_recording_result result = TB_INPUT_RECORDING_OK;

    TB_ASSERT(source != NULL && recording != NULL);
    *recording = NULL;
    result = tb_input_recording_read(source, header, sizeof(header));
    if (result != TB_INPUT_RECORDING_OK)
    {
        /* Shorter than any recording. */
        return result;
    }
    if (memcmp(header, TB_INPUT_RECORDING_MAGIC, TB_INPUT_RECORDING_MAGIC_BYTES) != 0)
    {
        return TB_INPUT_RECORDING_INVALID;
    }
    from = tb_input_bytes_get_u32(from, &version);
    from = tb_input_bytes_get_u32(from, &players);
    from = tb_input_bytes_get_u64(from, &definitions);
    from = tb_input_bytes_get_f64(from, &tick_seconds);
    from = tb_input_bytes_get_u64(from, &ticks);
    (void)tb_input_bytes_get_u64(from, &keys);
    if (version != TB_INPUT_RECORDING_VERSION)
    {
        return TB_INPUT_RECORDING_UNSUPPORTED;
    }
    if (players > TB_INPUT_MAX_PLAYERS)
    {
        return TB_INPUT_RECORDING_CORRUPT;
    }
    if (!tb_input_recording_body_bytes(ticks, keys, &body_bytes))
    {
        return TB_INPUT_RECORDING_TOO_LARGE;
    }
    body = (uint8_t *)tb_try_malloc(body_bytes);
    made = (tb_input_recording *)tb_try_calloc(1, sizeof(*made));
    if (body == NULL || made == NULL)
    {
        result = TB_INPUT_RECORDING_NO_MEMORY;
        goto failed;
    }
    result = tb_input_recording_read(source, body, body_bytes);
    if (result != TB_INPUT_RECORDING_OK)
    {
        goto failed;
    }
    (void)tb_input_bytes_get_u32(body + body_bytes - TB_INPUT_RECORDING_CHECKSUM_BYTES, &checksum);
    computed = tb_crc32_update(tb_crc32(header, sizeof(header)), body,
                               body_bytes - TB_INPUT_RECORDING_CHECKSUM_BYTES);
    if (computed != checksum)
    {
        result = TB_INPUT_RECORDING_CORRUPT;
        goto failed;
    }
    made->player_count = players;
    made->definitions = definitions;
    made->tick_count = (size_t)ticks;
    made->tick_capacity = (size_t)ticks;
    made->event_count = (size_t)keys;
    made->event_capacity = (size_t)keys;
    /* An array of none is served as one of one, so NULL is only no memory. */
    made->ticks = (tb_input_recorded_tick *)tb_try_calloc(made->tick_count, sizeof(*made->ticks));
    made->events = (tb_input_fed *)tb_try_calloc(made->event_count, sizeof(*made->events));
    if (made->ticks == NULL || made->events == NULL)
    {
        result = TB_INPUT_RECORDING_NO_MEMORY;
        goto failed;
    }
    if (!tb_input_recording_parse(made, body))
    {
        result = TB_INPUT_RECORDING_CORRUPT;
        goto failed;
    }
    tb_free(body);
    *recording = made;
    return TB_INPUT_RECORDING_OK;
failed:
    tb_free(body);
    tb_input_recording_destroy(made);
    return result;
}
