#ifndef TB_MIXER_INTERNAL_H
#define TB_MIXER_INTERNAL_H
#include "badger/mixer.h"
#include "badger/platform.h"

#include "../core/blocks.h"

/* One slot stays empty to distinguish an empty queue from a full one. */
#define TB_MIXER_COMMAND_SLOTS 257u

struct tb_mixer_clip
{
    tb_blocks blocks; /* Its mixer's, copied: a clip may outlive its mixer. */
    tb_audio_format format;
    size_t frames;
    float *samples;
    tb_sound_loop loops[TB_SOUND_MAX_LOOPS];
    size_t loop_count;
    tb_platform_atomic_size uses;
};

/* A ring of frames with one writer and one reader. `read` and `write` count
 * frames since the stream was made and are never wrapped: their difference is
 * what the ring holds, and each modulo the capacity is where it holds it. */
struct tb_mixer_stream
{
    tb_blocks blocks;       /* Its mixer's, copied: a stream may outlive its mixer. */
    tb_audio_format format; /* The mixer's channels, at the stream's own rate. */
    double step;            /* Stream frames for each output frame at pitch 1. */
    size_t capacity;        /* Frames the ring holds. */
    float *samples;
    tb_platform_atomic_size read;  /* Published by the consumer after each block. */
    tb_platform_atomic_size write; /* Published by the feeder after each write. */
    tb_platform_atomic_u32 ended;  /* The feeder has no more frames. */
    tb_platform_atomic_size underruns;
    tb_platform_atomic_size starved;
    tb_platform_atomic_size uses;
};

typedef struct tb_mixer_cursor
{
    size_t position;
    uint32_t remaining;
    bool looping;
} tb_mixer_cursor;

typedef struct tb_mixer_track
{
    tb_mixer_clip *clip;     /* What it plays: a clip, */
    tb_mixer_stream *stream; /* or a stream; both NULL for a free slot. */
    tb_mixer_voice handle;
    tb_mixer_bus bus;
    tb_mixer_cursor cursor;
    tb_sound_loop loop;
    size_t cycle;
    double fraction;
    double pitch;
    double balance[2];
    double gain;
    double target;
    double step;
    size_t fade_frames;
    bool stop_after_fade;
    bool paused;
    /* Of a stream, for the block being rendered. */
    size_t stream_read;
    size_t stream_end;
    bool stream_ended;
    bool starving;
} tb_mixer_track;

typedef struct tb_mixer_slot
{
    size_t reserved;                  /* Written and read only by the producer. */
    tb_platform_atomic_size finished; /* Published by the consumer. */
    tb_mixer_track track;             /* Consumer only. */
} tb_mixer_slot;

typedef enum tb_mixer_command_kind
{
    TB_MIXER_COMMAND_PLAY,
    TB_MIXER_COMMAND_FADE,
    TB_MIXER_COMMAND_STOP,
    TB_MIXER_COMMAND_PAUSE,
    TB_MIXER_COMMAND_RESUME,
    TB_MIXER_COMMAND_PAN,
    TB_MIXER_COMMAND_PITCH
} tb_mixer_command_kind;

typedef struct tb_mixer_command
{
    tb_mixer_command_kind kind;
    tb_mixer_voice handle;
    tb_mixer_voice old;
    tb_mixer_clip *clip;     /* Of a play: one of the two. */
    tb_mixer_stream *stream; /* Of a play: one of the two. */
    tb_mixer_play_desc desc;
    size_t fade_frames;
} tb_mixer_command;

struct tb_mixer
{
    tb_blocks blocks; /* Where it, its clips and its streams come from. */
    tb_audio_format format;
    tb_mixer_slot *slots;
    size_t limit;
    size_t serial;
    tb_platform_atomic_u32 volumes[TB_MIXER_BUS_COUNT];
    tb_platform_atomic_u32 paused[TB_MIXER_BUS_COUNT];
    tb_mixer_command commands[TB_MIXER_COMMAND_SLOTS];
    tb_platform_atomic_size read;
    tb_platform_atomic_size write;
};

void tb_mixer_drain(tb_mixer *mixer);
void tb_mixer_finish(tb_mixer_slot *slot);
#endif
