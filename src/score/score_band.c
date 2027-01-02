/* Which instruments play a score: what its parts ask for, as the catalog has it, and the keys of a
 * drum kit. */
#include "score_internal.h"

#include "badger/fmt.h"
#include "badger/instrument_catalog.h"
#include "badger/language.h"
#include "badger/str.h"
#include "badger/text.h"

#define KIT "jazz-drums"
/* The channel that is drums, as the format numbers them. */
#define DRUM_CHANNEL 10

typedef struct named
{
    tb_text text;
    const char *name;
} named;

/* Sounds of the format's list, by how they begin: the longer before the shorter. */
static const named sounds[] = {
    {TB_TEXT_INIT("keyboard.piano.electric"), "electric-piano"},
    {TB_TEXT_INIT("keyboard.clav"), "electric-piano"},
    {TB_TEXT_INIT("keyboard.organ"), "opl-organ"},
    {TB_TEXT_INIT("keyboard.accordion"), "opl-organ"},
    {TB_TEXT_INIT("keyboard.celesta"), "opl-chimes"},
    {TB_TEXT_INIT("keyboard"), "piano"},
    {TB_TEXT_INIT("pluck.bass.synth"), "synth-bass"},
    {TB_TEXT_INIT("pluck.bass"), "bass-guitar"},
    {TB_TEXT_INIT("pluck.guitar.electric"), "clean-guitar"},
    {TB_TEXT_INIT("pluck"), "acoustic-guitar"},
    {TB_TEXT_INIT("strings"), "snes-strings"},
    {TB_TEXT_INIT("brass"), "snes-brass"},
    {TB_TEXT_INIT("wind.reed.saxophone"), "fusion-lead"},
    {TB_TEXT_INIT("wind"), "snes-flute"},
    {TB_TEXT_INIT("voice"), "snes-choir"},
    {TB_TEXT_INIT("synth.bass"), "synth-bass"},
    {TB_TEXT_INIT("synth.pad"), "warm-pad"},
    {TB_TEXT_INIT("synth"), "fusion-lead"},
    {TB_TEXT_INIT("pitched-percussion"), "genesis-bell"},
    {TB_TEXT_INIT("metal.bells"), "genesis-bell"},
    {TB_TEXT_INIT("drum"), KIT},
    {TB_TEXT_INIT("metal"), KIT},
    {TB_TEXT_INIT("rattle"), KIT},
    {TB_TEXT_INIT("wood"), KIT},
};

/* Words of a name, in small letters: those that have another in them before it. */
static const named words[] = {
    {TB_TEXT_INIT("drum"), KIT},
    {TB_TEXT_INIT("percussion"), KIT},
    {TB_TEXT_INIT("clarinet"), "snes-flute"},
    {TB_TEXT_INIT("bassoon"), "snes-flute"},
    {TB_TEXT_INIT("flute"), "snes-flute"},
    {TB_TEXT_INIT("oboe"), "snes-flute"},
    {TB_TEXT_INIT("trombone"), "snes-brass"},
    {TB_TEXT_INIT("trumpet"), "snes-brass"},
    {TB_TEXT_INIT("horn"), "snes-brass"},
    {TB_TEXT_INIT("tuba"), "snes-brass"},
    {TB_TEXT_INIT("brass"), "snes-brass"},
    {TB_TEXT_INIT("sax"), "fusion-lead"},
    {TB_TEXT_INIT("jazz guitar"), "jazz-guitar"},
    {TB_TEXT_INIT("bass guitar"), "bass-guitar"},
    {TB_TEXT_INIT("acoustic"), "acoustic-guitar"},
    {TB_TEXT_INIT("classical guitar"), "acoustic-guitar"},
    {TB_TEXT_INIT("guitar"), "clean-guitar"},
    {TB_TEXT_INIT("contrabass"), "snes-strings"},
    {TB_TEXT_INIT("violin"), "snes-strings"},
    {TB_TEXT_INIT("viola"), "snes-strings"},
    {TB_TEXT_INIT("cello"), "snes-strings"},
    {TB_TEXT_INIT("string"), "snes-strings"},
    {TB_TEXT_INIT("electric piano"), "electric-piano"},
    {TB_TEXT_INIT("organ"), "opl-organ"},
    {TB_TEXT_INIT("piano"), "piano"},
    {TB_TEXT_INIT("bass"), "bass-guitar"},
    {TB_TEXT_INIT("soprano"), "snes-choir"},
    {TB_TEXT_INIT("alto"), "snes-choir"},
    {TB_TEXT_INIT("tenor"), "snes-choir"},
    {TB_TEXT_INIT("baritone"), "snes-choir"},
    {TB_TEXT_INIT("voice"), "snes-choir"},
    {TB_TEXT_INIT("choir"), "snes-choir"},
    {TB_TEXT_INIT("synth"), "fusion-lead"},
};

/* The keys of drums, by words of what they sound like or are called. */
static const struct
{
    tb_text text;
    float key;
} drums[] = {
    {TB_TEXT_INIT("bass-drum"), 36.0f}, {TB_TEXT_INIT("bass drum"), 36.0f},
    {TB_TEXT_INIT("kick"), 36.0f},      {TB_TEXT_INIT("stick"), 37.0f},
    {TB_TEXT_INIT("snare"), 38.0f},     {TB_TEXT_INIT("open hi"), 46.0f},
    {TB_TEXT_INIT("pedal"), 44.0f},     {TB_TEXT_INIT("hat"), 42.0f},
    {TB_TEXT_INIT("ride"), 51.0f},      {TB_TEXT_INIT("cymbal"), 49.0f},
    {TB_TEXT_INIT("crash"), 49.0f},     {TB_TEXT_INIT("floor"), 43.0f},
    {TB_TEXT_INIT("high tom"), 50.0f},  {TB_TEXT_INIT("low tom"), 45.0f},
    {TB_TEXT_INIT("tom"), 47.0f},
};

/* Where each drum is written on its staff, for a score that says no more of it: the steps from
 * middle C's line. */
static const struct
{
    int steps;
    float key;
} places[] = {
    {1, 44.0f},  /* D4: the hat, by foot. */
    {3, 36.0f},  /* F4: the kick. */
    {5, 43.0f},  /* A4: the floor tom. */
    {7, 38.0f},  /* C5: the snare. */
    {8, 45.0f},  /* D5: the middle tom. */
    {9, 48.0f},  /* E5: the high tom. */
    {10, 51.0f}, /* F5: the ride. */
    {11, 42.0f}, /* G5: the hat. */
    {12, 49.0f}, /* A5: the crash. */
};

/* Whether a text has another in it, which is in small letters. */
static bool has(tb_text text, tb_text small)
{
    for (size_t at = 0; at + small.length <= text.length; at++)
    {
        if (tb_text_equal_ascii_case(tb_text_sub(text, at, at + small.length), small))
        {
            return true;
        }
    }
    return false;
}

static const char *name_of_words(tb_text text)
{
    for (size_t index = 0; index < sizeof(words) / sizeof(words[0]); index++)
    {
        if (has(text, words[index].text))
        {
            return words[index].name;
        }
    }
    return NULL;
}

static const char *name_of_instrument(const tb_musicxml_instrument *of)
{
    for (size_t index = 0; index < sizeof(sounds) / sizeof(sounds[0]); index++)
    {
        if (tb_text_starts_with(of->sound, sounds[index].text))
        {
            return sounds[index].name;
        }
    }
    if (of->midi_unpitched > 0 || of->midi_channel == DRUM_CHANNEL)
    {
        return KIT;
    }
    if (of->midi_program > 0)
    {
        return tb_instrument_catalog_of_program(of->midi_program - 1);
    }
    return name_of_words(of->name);
}

const char *tb_score_instrument(const tb_musicxml_score *score, size_t part, size_t instrument)
{
    size_t count = 0;
    const tb_musicxml_instrument *const instruments = tb_musicxml_instruments(score, part, &count);
    tb_musicxml_part of = TB_ZERO;
    const char *name = instrument < count ? name_of_instrument(&instruments[instrument]) : NULL;
    if (name == NULL)
    {
        tb_musicxml_part_at(score, part, &of);
        name = name_of_words(of.name);
    }
    return name != NULL ? name : "piano";
}

bool tb_score_is_kit(const tb_musicxml_score *score, size_t part)
{
    size_t count = 0;
    const tb_musicxml_note *const notes = tb_musicxml_notes(score, part, &count);
    for (size_t index = 0; index < count; index++)
    {
        if (notes[index].kind != TB_MUSICXML_REST)
        {
            return notes[index].kind == TB_MUSICXML_UNPITCHED;
        }
    }
    return tb_str_equal(tb_score_instrument(score, part, 0), KIT);
}

float tb_score_drum_key(const tb_musicxml_score *score, size_t part, const tb_musicxml_note *note)
{
    static const char letters[] = "CDEFGAB";
    size_t count = 0;
    const tb_musicxml_instrument *const instruments = tb_musicxml_instruments(score, part, &count);
    int steps = (note->octave - 4) * 7;
    if (note->instrument < count)
    {
        const tb_musicxml_instrument *const of = &instruments[note->instrument];
        if (of->midi_unpitched > 0)
        {
            return (float)(of->midi_unpitched - 1);
        }
        for (size_t index = 0; index < sizeof(drums) / sizeof(drums[0]); index++)
        {
            if (has(of->sound, drums[index].text) || has(of->name, drums[index].text))
            {
                return drums[index].key;
            }
        }
    }
    if (note->kind == TB_MUSICXML_PITCHED)
    {
        /* A file that writes its drums as the keys of MIDI. */
        return (float)tb_fraction_to_double(note->sounding);
    }
    for (int letter = 0; letter < 7; letter++)
    {
        steps += letters[letter] == note->step ? letter : 0;
    }
    for (size_t index = 0; index < sizeof(places) / sizeof(places[0]); index++)
    {
        if (places[index].steps == steps)
        {
            return places[index].key;
        }
    }
    return 38.0f;
}

/* ---------------------------------------------------------------------------
 * The band.
 * ------------------------------------------------------------------------- */

static tb_band_result give_instrument(tb_band *band, size_t part, size_t number, const char *name)
{
    tb_instrument_preset *preset = NULL;
    if (tb_instrument_catalog_load(tb_band_types(band), name, NULL, &preset) != TB_INSTRUMENT_OK)
    {
        return TB_BAND_NOT_FOUND;
    }
    const tb_band_result result = tb_band_set_instrument(band, part, (uint32_t)number, preset);
    tb_instrument_preset_destroy(preset);
    return result;
}

static tb_band_result add_part(tb_band *band, const tb_musicxml_score *score, size_t part,
                               tb_score_choose *choose, void *user)
{
    tb_musicxml_part of = TB_ZERO;
    char label[TB_BAND_NAME_SIZE] = {0};
    size_t count = 0;
    size_t made = 0;
    const tb_musicxml_instrument *const instruments = tb_musicxml_instruments(score, part, &count);
    tb_band_result result = TB_BAND_OK;
    tb_musicxml_part_at(score, part, &of);
    (void)tb_fmt_buffer(label, sizeof(label), "%.*s", (int)of.name.length, of.name.bytes);
    const size_t needed = count == 0 || tb_score_is_kit(score, part) ? 1 : count;
    for (size_t number = 0; number < needed && result == TB_BAND_OK; number++)
    {
        const char *const usual =
            tb_score_is_kit(score, part) ? KIT : tb_score_instrument(score, part, number);
        const char *const name = choose != NULL ? choose(user, score, part, number, usual) : usual;
        result = number == 0 ? tb_band_add(band, label, name, &made)
                             : give_instrument(band, made, number, name);
    }
    if (result == TB_BAND_OK && count > 0)
    {
        /* As MIDI has it, a volume is the square root of a gain. */
        const double volume = tb_fraction_to_double(instruments[0].volume) / 100.0;
        tb_band_set_gain(band, made, (float)(volume * volume));
        tb_band_set_pan(band, made, (float)(tb_fraction_to_double(instruments[0].pan) / 90.0));
    }
    return result;
}

tb_band_result tb_score_add_parts(tb_band *band, const tb_musicxml_score *score,
                                  tb_score_choose *choose, void *user)
{
    tb_band_result result = tb_band_part_count(band) == 0 ? TB_BAND_OK : TB_BAND_INVALID;
    for (size_t part = 0; part < tb_musicxml_part_count(score) && result == TB_BAND_OK; part++)
    {
        result = add_part(band, score, part, choose, user);
    }
    return result;
}
