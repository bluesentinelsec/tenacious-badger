#include "tune.h"

#define BARS 8
#define STEPS_IN_A_BAR 16

size_t tune_write(tune_note notes[TUNE_MOST_NOTES])
{
    static const float chords[BARS][4] = {
        {45.0f, 57.0f, 60.0f, 64.0f}, {41.0f, 57.0f, 60.0f, 65.0f}, {48.0f, 55.0f, 60.0f, 64.0f},
        {43.0f, 55.0f, 59.0f, 62.0f}, {45.0f, 57.0f, 60.0f, 64.0f}, {41.0f, 57.0f, 60.0f, 65.0f},
        {40.0f, 56.0f, 59.0f, 64.0f}, {45.0f, 57.0f, 60.0f, 64.0f}};
    static const int melody[8] = {3, 2, 1, 2, 3, 3, 2, 1};
    size_t count = 0;

    for (int bar = 0; bar < BARS; bar++)
    {
        const int start = bar * STEPS_IN_A_BAR;
        for (int step = 0; step < 8; step++)
        {
            notes[count++] = (tune_note){TUNE_BASS, start + step * 2, 2,
                                         chords[bar][0] + (step % 4 == 3 ? 12.0f : 0.0f) - 12.0f,
                                         step % 4 == 0 ? 0.9f : 0.7f};
            notes[count++] =
                (tune_note){TUNE_LEAD, start + step * 2, step % 4 == 3 ? 1 : 2,
                            chords[bar][melody[step]] + 12.0f, step % 2 == 0 ? 0.8f : 0.55f};
        }
        for (int tone = 1; tone < 4; tone++)
        {
            notes[count++] =
                (tune_note){TUNE_LEAD, start, STEPS_IN_A_BAR - 2, chords[bar][tone], 0.45f};
        }
    }
    return count;
}
