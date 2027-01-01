#include "badger/music_event.h"

#include "badger/language.h"

tb_music_event tb_music_note_on(uint32_t frame, uint32_t id, float note, float velocity)
{
    return TB_LITERAL(tb_music_event){
        .kind = TB_MUSIC_NOTE_ON, .frame = frame, .id = id, .note = note, .value = velocity};
}

tb_music_event tb_music_note_off(uint32_t frame, uint32_t id)
{
    return TB_LITERAL(tb_music_event){.kind = TB_MUSIC_NOTE_OFF, .frame = frame, .id = id};
}

tb_music_event tb_music_control(uint32_t frame, tb_music_event_kind kind, float value)
{
    return TB_LITERAL(tb_music_event){.kind = kind, .frame = frame, .value = value};
}

tb_music_event tb_music_parameter(uint32_t frame, uint32_t index, float value)
{
    return TB_LITERAL(tb_music_event){
        .kind = TB_MUSIC_PARAMETER, .frame = frame, .index = index, .value = value};
}

const char *tb_articulation_name(tb_articulation articulation)
{
    static const char *const names[TB_ARTICULATION_COUNT] = {"normal", "mute",  "ghost",
                                                             "legato", "slide", "harmonic"};
    return (unsigned)articulation < TB_ARTICULATION_COUNT ? names[articulation] : "unknown";
}
