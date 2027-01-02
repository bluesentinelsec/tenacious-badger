/* The piano, played with no window and no device: keys as the window would
 * give them, and what is then heard, a block at a time.
 *
 * Exit status: 0 when it did what its keys said; 1, with what differed on
 * standard error, when it did not. */
#include "piano.h"

#include "badger/fmt.h"
#include "badger/instrument_catalog.h"

#include <math.h>
#include <stdlib.h>

#define RATE 48000
#define BLOCK 128
#define CHANNELS 2
/* Two seconds. */
#define A_WHILE (2 * RATE / BLOCK)

static int failures = 0;

static void expect(bool holds, const char *what)
{
    if (!holds)
    {
        (void)tb_fmt_print_error("piano_test: %s\n", what);
        failures++;
    }
}

/* The loudest sample of some blocks. */
static float loudest(piano *state, size_t blocks)
{
    float peak = 0.0f;

    for (size_t block = 0; block < blocks; block++)
    {
        float output[BLOCK * CHANNELS] = {0};
        piano_render(state, output, BLOCK, CHANNELS);
        for (size_t sample = 0; sample < BLOCK * CHANNELS; sample++)
        {
            peak = fmaxf(peak, fabsf(output[sample]));
        }
    }
    return peak;
}

static size_t voices(const piano *state)
{
    tb_band_status status = {0};

    tb_band_get_status(state->band, &status);
    return status.voices;
}

static void press(piano *state, tb_key key)
{
    expect(piano_key(state, key, true, false), "a key of the piano is taken");
}

static void release(piano *state, tb_key key)
{
    (void)piano_key(state, key, false, false);
}

static void check_keys(piano *state)
{
    size_t of_one = 0;

    expect(piano_wait(state) < 0.0, "nothing was waited for before a key");
    expect(loudest(state, 4) == 0.0f, "nothing is heard before a key");
    press(state, TB_KEY_Z);
    expect(loudest(state, 1) > 0.0f, "a key is heard in the block after it");
    expect(piano_wait(state) >= 0.0, "how long a key waited is known");
    of_one = voices(state);
    (void)piano_key(state, TB_KEY_Z, true, true);
    (void)loudest(state, 1);
    expect(voices(state) == of_one,
           "a key held down is one note, however often the system repeats it");
    expect(piano_is_held(state, 0) && !piano_is_held(state, 1), "the key shown is the one held");
    /* The note begun in one octave is let go from another. */
    (void)piano_key(state, TB_KEY_RIGHT, true, false);
    expect(state->octave == 4, "Right is an octave up");
    release(state, TB_KEY_Z);
    (void)loudest(state, A_WHILE);
    expect(voices(state) == 0, "a key that is let go dies away");
    (void)piano_key(state, TB_KEY_LEFT, true, false);
    expect(!piano_key(state, TB_KEY_TAB, true, false), "Tab is the window's");
}

static void check_pedal(piano *state)
{
    (void)piano_key(state, TB_KEY_SPACE, true, false);
    press(state, TB_KEY_Q);
    (void)loudest(state, 1);
    release(state, TB_KEY_Q);
    (void)loudest(state, A_WHILE / 2);
    expect(voices(state) > 0, "the pedal holds a note that was let go");
    (void)piano_key(state, TB_KEY_SPACE, false, false);
    (void)loudest(state, A_WHILE);
    expect(voices(state) == 0, "and lets it go");
}

static void check_force(piano *state)
{
    float soft = 0.0f;

    for (int step = 0; step < 20; step++)
    {
        (void)piano_key(state, TB_KEY_DOWN, true, true);
    }
    press(state, TB_KEY_Z);
    soft = loudest(state, 100);
    piano_let_go(state);
    (void)loudest(state, A_WHILE);
    for (int step = 0; step < 20; step++)
    {
        (void)piano_key(state, TB_KEY_UP, true, true);
    }
    press(state, TB_KEY_Z);
    expect(loudest(state, 100) > 2.0f * soft, "a key struck harder is louder");
    piano_let_go(state);
    (void)loudest(state, A_WHILE);
    expect(voices(state) == 0, "a window that loses the keyboard holds nothing");
}

static void check_mouse(piano *state)
{
    piano_touch(state, 4);
    piano_touch(state, 5);
    (void)loudest(state, 1);
    expect(piano_is_held(state, 5) && !piano_is_held(state, 4), "the mouse holds one key");
    piano_touch(state, -1);
    (void)loudest(state, A_WHILE);
    expect(voices(state) == 0, "and lets it go");
}

/* Every instrument of the catalog answers, and a handful of its keys at once
 * stays within what a device can play. */
static void check_instruments(piano *state)
{
    static const tb_key chord[] = {TB_KEY_Z, TB_KEY_C, TB_KEY_B, TB_KEY_Q, TB_KEY_E};

    for (size_t index = 0; index < tb_instrument_catalog_count(); index++)
    {
        const tb_instrument_catalog_entry entry = tb_instrument_catalog_at(index);
        float peak = 0.0f;

        piano_choose(state, index);
        for (size_t step = 0; step < 4; step++)
        {
            (void)loudest(state, 1);
            piano_update(state);
        }
        expect(!state->waits, "an instrument is taken up within a few blocks");
        for (size_t key = 0; key < sizeof(chord) / sizeof(chord[0]); key++)
        {
            press(state, chord[key]);
        }
        peak = loudest(state, RATE / BLOCK);
        if (peak < 0.01f || peak > 1.0f)
        {
            (void)tb_fmt_print_error("piano_test: a chord of %s is %.3f loud\n", entry.name,
                                     (double)peak);
            failures++;
        }
        piano_let_go(state);
        (void)loudest(state, A_WHILE);
    }
}

int main(void)
{
    piano state = {0};

    if (!piano_open(&state, RATE))
    {
        return EXIT_FAILURE;
    }
    check_keys(&state);
    check_pedal(&state);
    check_force(&state);
    check_mouse(&state);
    check_instruments(&state);
    piano_close(&state);
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
