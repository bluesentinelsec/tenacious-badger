/* The three synthesizers held to each other: the same music, and what each
 * took to write. What each costs is for main.c to measure, since a test may
 * share its machine.
 *
 *     synth_three_ways_test WITH_PRIMITIVES.c WITH_A_BAND.c WITH_OWN_PARTS.c
 *
 * Exit status: 0 when they are alike and the second is about half of the
 * first; 1, with what is not on standard error. */
#include "tune.h"

#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/memory.h"
#include "badger/path.h"

#include <math.h>
#include <stdlib.h>

#define RATE 48000
#define FRAMES ((size_t)(TUNE_SECONDS * RATE))
#define BLOCK 256
#define WAYS 3
/* A twentieth of a second, in which a note's rise or fall is heard. */
#define WINDOW (RATE / 20)
#define MOST_SOURCE_BYTES ((size_t)1 << 20)

static int failures = 0;

static void expect(bool holds, const char *what, const char *of, double found)
{
    if (!holds)
    {
        (void)tb_fmt_print_error("three_ways_test: %s: %s: %g\n", of, what, found);
        failures++;
    }
}

static float *play(const way *by)
{
    float *const samples = tb_calloc(FRAMES * 2, sizeof(*samples));
    void *const state = by->make((float)RATE);

    expect(state != NULL, "it is made", by->name, 0.0);
    for (size_t at = 0; state != NULL && at < FRAMES; at += BLOCK)
    {
        by->render(state, samples + at * 2, FRAMES - at < BLOCK ? FRAMES - at : BLOCK);
    }
    by->release(state);
    return samples;
}

static double decibels(double power)
{
    return 10.0 * log10(power + 1e-12);
}

/* How alike two are as waves, from 1 for the same to 0; and how far apart
 * their loudness is in the window where it is farthest, on either side. */
static void compare(const way *by, const float *samples, const float *with)
{
    double both = 0.0;
    double one = 0.0;
    double other = 0.0;
    double farthest = 0.0;

    for (size_t side = 0; side < 2; side++)
    {
        for (size_t window = 0; window < FRAMES / WINDOW; window++)
        {
            double power = 0.0;
            double power_with = 0.0;
            for (size_t frame = window * WINDOW; frame < (window + 1) * WINDOW; frame++)
            {
                const double sample = (double)samples[frame * 2 + side];
                const double sample_with = (double)with[frame * 2 + side];
                power += sample * sample;
                power_with += sample_with * sample_with;
                both += sample * sample_with;
            }
            one += power;
            other += power_with;
            farthest =
                fmax(farthest, fabs(decibels(power / WINDOW) - decibels(power_with / WINDOW)));
        }
    }
    const double alike = both / sqrt(one * other + 1e-30);
    (void)tb_fmt_print("%-12s alike %.4f, loudness within %.2f dB\n", by->name, alike, farthest);
    expect(alike > 0.97, "its wave is the first's", by->name, alike);
    expect(farthest < 1.0, "it is as loud as the first at every moment", by->name, farthest);
}

/* Lines that have more on them than a brace, spaces or a comment. */
static size_t count_lines(const char *path)
{
    tb_fs_buffer text = {0};
    size_t lines = 0;
    bool within = false; /* A comment. */
    bool code = false;

    if (tb_fs_read_file(tb_path_from_string(path), NULL, MOST_SOURCE_BYTES, &text) != TB_FS_OK)
    {
        expect(false, "its source is read", path, 0.0);
        return 0;
    }
    for (size_t at = 0; at < text.length; at++)
    {
        const char now = (char)text.data[at];
        const char next = at + 1 < text.length ? (char)text.data[at + 1] : '\0';
        if (now == '\n')
        {
            lines += code ? 1 : 0;
            code = false;
        }
        else if (within)
        {
            within = now != '*' || next != '/';
            at += within ? 0 : 1;
        }
        else if (now == '/' && next == '*')
        {
            within = true;
            at++;
        }
        else if (now != ' ' && now != '{' && now != '}')
        {
            code = true;
        }
    }
    tb_fs_buffer_free(&text);
    return lines;
}

static void check_sizes(char **paths)
{
    const size_t primitives = count_lines(paths[0]);
    const size_t band = count_lines(paths[1]);
    const size_t own = count_lines(paths[2]);
    const double share = (double)band / (double)(primitives > 0 ? primitives : 1);

    (void)tb_fmt_print("lines: primitives %zu, a band %zu, own parts %zu more\n", primitives, band,
                       own);
    expect(share < 0.6, "it is about half of the first", with_a_band.name, share);
}

int main(int count, char **values)
{
    static const way *const ways[WAYS] = {&with_primitives, &with_a_band, &with_own_parts};
    float *played[WAYS] = {0};

    if (count != 1 + WAYS)
    {
        (void)tb_fmt_print_error("usage: three_ways_test SOURCE SOURCE SOURCE\n");
        return EXIT_FAILURE;
    }
    for (size_t index = 0; index < WAYS; index++)
    {
        played[index] = play(ways[index]);
    }
    for (size_t index = 1; index < WAYS; index++)
    {
        compare(ways[index], played[index], played[0]);
    }
    check_sizes(values + 1);
    for (size_t index = 0; index < WAYS; index++)
    {
        tb_free(played[index]);
    }
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
