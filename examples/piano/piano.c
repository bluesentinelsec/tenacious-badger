#include "piano.h"

#include "badger/instrument_catalog.h"
#include "badger/text.h"

/* Keys are played over one another, so each is well below the loudest. */
#define HEADROOM 0.35f
/* Where an instrument begins: a drum kit's lowest drum is an octave below. */
#define USUAL_OCTAVE 3
#define DRUM_OCTAVE 2
#define SOFTEST 0.1f
#define VELOCITY_STEP 0.1f
#define NANOSECONDS 1000000000.0

/* The two rows that play, as trackers have had them: the lower from the
 * lowest C, with the row above it for its black keys, and the upper an octave
 * above. They overlap, so that both hands have room. */
static const struct
{
    tb_key key;
    int step; /* Semitones from the lowest C. */
} rows[] = {
    {TB_KEY_Z, 0},  {TB_KEY_S, 1},  {TB_KEY_X, 2},  {TB_KEY_D, 3},  {TB_KEY_C, 4},  {TB_KEY_V, 5},
    {TB_KEY_G, 6},  {TB_KEY_B, 7},  {TB_KEY_H, 8},  {TB_KEY_N, 9},  {TB_KEY_J, 10}, {TB_KEY_M, 11},
    {TB_KEY_Q, 12}, {TB_KEY_2, 13}, {TB_KEY_W, 14}, {TB_KEY_3, 15}, {TB_KEY_E, 16}, {TB_KEY_R, 17},
    {TB_KEY_5, 18}, {TB_KEY_T, 19}, {TB_KEY_6, 20}, {TB_KEY_Y, 21}, {TB_KEY_7, 22}, {TB_KEY_U, 23},
    {TB_KEY_I, 24}, {TB_KEY_9, 25}, {TB_KEY_O, 26}, {TB_KEY_0, 27}, {TB_KEY_P, 28},
};
#define ROW_COUNT (sizeof(rows) / sizeof(rows[0]))

static int lowest_note(const piano *state)
{
    return 12 * (state->octave + 1);
}

bool piano_open(piano *state, uint32_t rate)
{
    *state = (piano){.octave = USUAL_OCTAVE, .velocity = 0.7f};
    if (tb_band_create(&(tb_band_options){.rate = (float)rate}, &state->band) != TB_BAND_OK)
    {
        return false;
    }
    if (tb_band_add(state->band, "keys", "piano", NULL) != TB_BAND_OK)
    {
        piano_close(state);
        return false;
    }
    (void)tb_instrument_catalog_find("piano", &state->wanted);
    tb_band_set_gain(state->band, 0, HEADROOM);
    return true;
}

void piano_close(piano *state)
{
    tb_band_destroy(state->band);
    state->band = NULL;
}

static void send(piano *state, tb_music_event event)
{
    (void)tb_band_send(state->band, 0, &event);
}

/* One thing holds another note, or none. */
static void hold(piano *state, size_t holder, int note)
{
    const uint32_t id = (uint32_t)holder + 1;

    if (state->held[holder] == note + 1)
    {
        return;
    }
    if (state->held[holder] != 0)
    {
        send(state, tb_music_note_off(0, id));
    }
    state->held[holder] = note + 1;
    if (note >= 0)
    {
        send(state, tb_music_note_on(0, id, (float)note, state->velocity));
        /* After it is sent, so that the block that hears of this has it. */
        tb_platform_atomic_size_store(&state->pressed, (size_t)tb_platform_clock_nanoseconds());
    }
}

void piano_let_go(piano *state)
{
    for (size_t holder = 0; holder < PIANO_HOLDERS; holder++)
    {
        hold(state, holder, -1);
    }
    state->pedal = false;
    send(state, tb_music_control(0, TB_MUSIC_SUSTAIN, 0.0f));
}

void piano_choose(piano *state, size_t instrument)
{
    const tb_instrument_catalog_entry entry = tb_instrument_catalog_at(instrument);
    const bool drums = tb_text_ends_with(tb_text_from_cstr(entry.name), TB_TEXT("drums"));

    state->wanted = instrument;
    state->octave = drums ? DRUM_OCTAVE : USUAL_OCTAVE;
    state->waits = true;
    piano_update(state);
}

void piano_update(piano *state)
{
    tb_instrument_preset *preset = NULL;

    if (!state->waits)
    {
        return;
    }
    const tb_instrument_catalog_entry entry = tb_instrument_catalog_at(state->wanted);
    if (tb_instrument_catalog_load(tb_band_types(state->band), entry.name, NULL, &preset) !=
        TB_INSTRUMENT_OK)
    {
        state->waits = false;
        return;
    }
    state->waits = tb_band_set_instrument(state->band, 0, 0, preset) == TB_BAND_BUSY;
    tb_instrument_preset_destroy(preset);
}

static void change_octave(piano *state, int by)
{
    const int octave = state->octave + by;

    if (octave >= PIANO_LOWEST_OCTAVE && octave <= PIANO_HIGHEST_OCTAVE)
    {
        state->octave = octave;
    }
}

static void change_velocity(piano *state, float by)
{
    const float velocity = state->velocity + by;

    state->velocity = velocity < SOFTEST ? SOFTEST : velocity > 1.0f ? 1.0f : velocity;
}

/* The keys that are no notes. */
static bool control(piano *state, tb_key key, bool down)
{
    if (key == TB_KEY_SPACE)
    {
        if (state->pedal != down)
        {
            state->pedal = down;
            send(state, tb_music_control(0, TB_MUSIC_SUSTAIN, down ? 1.0f : 0.0f));
        }
        return true;
    }
    if (key != TB_KEY_LEFT && key != TB_KEY_RIGHT && key != TB_KEY_UP && key != TB_KEY_DOWN)
    {
        return false;
    }
    if (down && (key == TB_KEY_LEFT || key == TB_KEY_RIGHT))
    {
        change_octave(state, key == TB_KEY_LEFT ? -1 : 1);
    }
    else if (down)
    {
        change_velocity(state, key == TB_KEY_DOWN ? -VELOCITY_STEP : VELOCITY_STEP);
    }
    return true;
}

bool piano_key(piano *state, tb_key key, bool down, bool repeat)
{
    for (size_t index = 0; index < ROW_COUNT; index++)
    {
        if (rows[index].key == key)
        {
            if (!repeat)
            {
                hold(state, (size_t)key, down ? lowest_note(state) + rows[index].step : -1);
            }
            return true;
        }
    }
    return control(state, key, down);
}

void piano_touch(piano *state, int key)
{
    hold(state, PIANO_MOUSE, key < 0 || key >= PIANO_KEYS ? -1 : lowest_note(state) + key);
}

bool piano_is_held(const piano *state, int key)
{
    for (size_t holder = 0; holder < PIANO_HOLDERS; holder++)
    {
        if (state->held[holder] == lowest_note(state) + key + 1)
        {
            return true;
        }
    }
    return false;
}

tb_key piano_key_of(int key)
{
    for (size_t index = 0; index < ROW_COUNT; index++)
    {
        if (rows[index].step == key)
        {
            return rows[index].key;
        }
    }
    return TB_KEY_UNKNOWN;
}

void piano_render(void *context, float *output, size_t frames, uint32_t channels)
{
    piano *const state = context;
    const size_t pressed = tb_platform_atomic_size_exchange(&state->pressed, 0);

    if (pressed != 0)
    {
        tb_platform_atomic_size_store(&state->waited,
                                      (size_t)tb_platform_clock_nanoseconds() - pressed + 1);
    }
    tb_band_render(state->band, output, frames, channels);
}

double piano_wait(const piano *state)
{
    const size_t waited = tb_platform_atomic_size_load(&state->waited);

    return waited == 0 ? -1.0 : (double)(waited - 1) / NANOSECONDS;
}
