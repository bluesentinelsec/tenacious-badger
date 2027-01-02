#ifndef TB_MIXER_INTERNAL_H
#define TB_MIXER_INTERNAL_H
#include "badger/mixer.h"
#include "badger/platform.h"
#include "badger/resampler.h"

#include "../core/blocks.h"

/* One slot stays empty to distinguish an empty queue from a full one. */
#define TB_MIXER_COMMAND_SLOTS 257u

/* Frames mixed at a time. */
#define TB_MIXER_BLOCK TB_MIXER_UNIT_MOST_FRAMES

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

/* How fast a stream is read at most with the resampler; past it, and where nothing is between its
 * frames, it is read frame by frame. */
#define TB_MIXER_RESAMPLED_MOST 4.0
/* Frames on each side of a place that the resampler may read at that speed. */
#define TB_MIXER_RESAMPLED_REACH ((size_t)96)
/* Frames of a stream that a block reads with it at most: what it is about to play, and those
 * beside. */
#define TB_MIXER_RESAMPLED_FRAMES                                                                  \
    ((size_t)TB_MIXER_RESAMPLED_MOST * TB_MIXER_BLOCK + 2 * TB_MIXER_RESAMPLED_REACH + 2)

/* A ring of frames with one writer and one reader. `read` and `write` count
 * frames since the stream was made and are never wrapped: their difference is
 * what the ring holds, and each modulo the size is where it holds it. The size is the capacity and
 * a little more, so that the frames just played stay for the resampler to look back at. */
struct tb_mixer_stream
{
    tb_blocks blocks;       /* Its mixer's, copied: a stream may outlive its mixer. */
    tb_audio_format format; /* The mixer's channels, at the stream's own rate. */
    double step;            /* Stream frames for each output frame at pitch 1. */
    size_t capacity;        /* Frames the ring holds to be played. */
    size_t size;            /* Frames it has room for. */
    float *samples;
    tb_platform_atomic_size read;  /* Published by the consumer after each block. */
    tb_platform_atomic_size write; /* Published by the feeder after each write. */
    tb_platform_atomic_u32 ended;  /* The feeder has no more frames. */
    tb_platform_atomic_size underruns;
    tb_platform_atomic_size starved;
    tb_platform_atomic_size uses;
};

struct tb_mixer_unit
{
    tb_blocks blocks; /* Its mixer's, copied: a unit may outlive its mixer. */
    uint32_t channels;
    tb_audio_render_function *render;
    void *context;
    tb_platform_atomic_size uses;
};

/* A value on its way to another in a straight line. */
typedef struct tb_mixer_ramp
{
    double value;
    double target;
    double step;
    size_t left;
} tb_mixer_ramp;

typedef struct tb_mixer_cursor
{
    size_t position;
    uint32_t remaining;
    bool looping;
} tb_mixer_cursor;

typedef struct tb_mixer_track
{
    tb_mixer_clip *clip;     /* What it plays: a clip, */
    tb_mixer_stream *stream; /* a stream, */
    tb_mixer_unit *unit;     /* or a unit; all NULL for a free slot. */
    tb_mixer_voice handle;
    tb_mixer_bus bus;
    tb_mixer_cursor cursor;
    tb_sound_loop loop;
    size_t cycle;
    double fraction;
    double pitch;
    tb_mixer_ramp gain;
    tb_mixer_ramp balance[2];
    tb_mixer_ramp place[2];
    tb_mixer_ramp held; /* 1 while it plays and 0 while it is held. */
    double place_pitch;
    size_t wait; /* Frames to go before it begins. */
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
    int priority;                     /* As above. */
    tb_platform_atomic_size finished; /* Published by the consumer. */
    /* The place last given, and the voice it is for, which is written last. A place read while the
     * next is written has a side of each, for a block. */
    tb_platform_atomic_u32 place[3];
    tb_platform_atomic_size place_serial;
    tb_mixer_track track; /* Consumer only. */
} tb_mixer_slot;

typedef enum tb_mixer_command_kind
{
    TB_MIXER_COMMAND_PLAY,
    TB_MIXER_COMMAND_FADE,
    TB_MIXER_COMMAND_STOP,
    TB_MIXER_COMMAND_PAUSE,
    TB_MIXER_COMMAND_RESUME,
    TB_MIXER_COMMAND_PAN,
    TB_MIXER_COMMAND_PITCH,
    TB_MIXER_COMMAND_BUS_UNIT
} tb_mixer_command_kind;

typedef struct tb_mixer_command
{
    tb_mixer_command_kind kind;
    tb_mixer_voice handle;
    tb_mixer_voice old;
    tb_mixer_clip *clip;     /* Of a play: one of the three. */
    tb_mixer_stream *stream; /* Of a play: one of the three. */
    tb_mixer_unit *unit;     /* Of a play: one of the three. Of a bus: it, or NULL. */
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
    tb_platform_atomic_size smoothing;
    tb_platform_atomic_size frame;
    /* The consumer's own. */
    tb_mixer_ramp levels[TB_MIXER_BUS_COUNT];
    tb_mixer_unit *units[TB_MIXER_BUS_COUNT];
    bool heard[TB_MIXER_BUS_COUNT];   /* Whether a bus had anything in it in the last block. */
    double *sums[TB_MIXER_BUS_COUNT]; /* A block of each bus. */
    float *scratch;                   /* A block for a unit. */
    /* For streams read between their frames; made before the first stream is queued. */
    tb_resampler *resampler;
    float *read_ahead; /* TB_MIXER_RESAMPLED_FRAMES of a channel. */
    float *resampled;  /* A block of each channel, one after another. */
};

void tb_mixer_drain(tb_mixer *mixer);
void tb_mixer_finish(tb_mixer_slot *slot);
void tb_mixer_take_unit(tb_mixer *mixer, size_t bus);
#endif
