#include "badger/sound_parameter.h"

#include "badger/assert.h"
#include "badger/str.h"

#include <math.h>
#include <string.h>

static bool is_named(const char *name, const char *text, size_t length)
{
    return tb_str_length(name) == length && memcmp(name, text, length) == 0;
}

size_t tb_sound_parameter_find(const tb_sound_parameter *parameters, size_t count, const char *name,
                               size_t length)
{
    TB_ASSERT(parameters != NULL || count == 0);
    TB_ASSERT(name != NULL);
    for (size_t index = 0; index < count; index++)
    {
        if (is_named(parameters[index].name, name, length))
        {
            return index;
        }
    }
    return count;
}

float tb_sound_parameter_keep(const tb_sound_parameter *parameter, float value)
{
    TB_ASSERT(parameter != NULL);
    float kept = isnan(value) ? parameter->normal : value;
    if (parameter->unit == TB_SOUND_UNIT_COUNT || parameter->unit == TB_SOUND_UNIT_SWITCH ||
        parameter->unit == TB_SOUND_UNIT_CHOICE)
    {
        kept = floorf(kept + 0.5f);
    }
    if (kept < parameter->minimum)
    {
        return parameter->minimum;
    }
    return kept > parameter->maximum ? parameter->maximum : kept;
}

bool tb_sound_parameter_choice(const tb_sound_parameter *parameter, const char *name, size_t length,
                               float *value)
{
    TB_ASSERT(parameter != NULL);
    TB_ASSERT(name != NULL);
    TB_ASSERT(value != NULL);
    if (parameter->unit != TB_SOUND_UNIT_CHOICE || parameter->choices == NULL)
    {
        return false;
    }
    for (size_t index = 0; index <= (size_t)parameter->maximum; index++)
    {
        if (is_named(parameter->choices[index], name, length))
        {
            *value = (float)index;
            return true;
        }
    }
    return false;
}

const char *tb_sound_unit_name(tb_sound_unit unit)
{
    switch (unit)
    {
    case TB_SOUND_UNIT_HERTZ:
        return "Hz";
    case TB_SOUND_UNIT_SECONDS:
        return "s";
    case TB_SOUND_UNIT_DECIBELS:
        return "dB";
    case TB_SOUND_UNIT_SEMITONES:
        return "st";
    case TB_SOUND_UNIT_CENTS:
        return "ct";
    case TB_SOUND_UNIT_NONE:
    case TB_SOUND_UNIT_COUNT:
    case TB_SOUND_UNIT_SWITCH:
    case TB_SOUND_UNIT_CHOICE:
        break;
    }
    return "";
}
