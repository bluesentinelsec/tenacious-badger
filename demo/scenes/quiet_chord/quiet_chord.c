/* Quiet Chord: a soft major chord, looping through the host's mixer at
 * about -36 dBFS, with bars that breathe with it. The chord is made in the
 * load, a slice a frame behind the black, to show a load's progress; it
 * fades out when the scene pauses and back in when it resumes, and stops
 * when the scene is left. */
#include "demo.h"

#include "badger/canvas.h"
#include "badger/math.h"
#include "badger/memory.h"
#include "badger/mixer.h"
#include "badger/sound.h"
#include "badger/viewport.h"

/* The chord: its rate, its length, which loops seamlessly because each
 * note makes whole cycles in it, and the slices the load makes it in. */
#define CHORD_RATE 48000u
#define CHORD_SECONDS 4u
#define CHORD_FRAMES (CHORD_RATE * CHORD_SECONDS)
#define CHORD_SLICES 8u

/* The notes, in hertz: A, a near C sharp, and E. */
static const float chord_notes[] = {220.0f, 275.0f, 330.0f};
#define CHORD_NOTE_COUNT (sizeof(chord_notes) / sizeof(chord_notes[0]))

/* The chord's peak: -36 dBFS, shared by its notes. */
#define CHORD_PEAK 0.0158f

/* Frames a pause's fade takes: 50 milliseconds. */
#define CHORD_FADE_FRAMES (CHORD_RATE / 20u)

/* The bars: how many, and their size in units of the design. */
#define CHORD_BARS 24u
#define CHORD_BAR_WIDTH 28.0f
#define CHORD_BAR_GAP 12.0f
#define CHORD_BAR_HEIGHT 320.0f

typedef struct chord_scene
{
    tb_sound *sound; /* Made by the load. */
    size_t made;     /* Frames of it made. */
    tb_mixer_clip *clip;
    tb_mixer_voice voice;
    tb_mixer *mixer;
} chord_scene;

static bool chord_create(demo_context *context, void **state)
{
    chord_scene *const scene = tb_calloc(1, sizeof(*scene));
    const tb_sound_spec spec = {
        .format = TB_SOUND_FORMAT_F32, .sample_rate = CHORD_RATE, .channels = 1};

    *state = scene;
    if (tb_sound_create(&spec, CHORD_FRAMES, NULL, &scene->sound) != TB_SOUND_OK)
    {
        demo_log(context, "the chord could not be made");
        return false;
    }
    return true;
}

/* One slice of the chord a frame; then a clip of it for the mixer. */
static demo_load chord_load(demo_context *context, void *state, float *progress)
{
    chord_scene *const scene = state;
    const size_t slice = CHORD_FRAMES / CHORD_SLICES;
    const size_t end = scene->made + slice < CHORD_FRAMES ? scene->made + slice : CHORD_FRAMES;

    for (size_t frame = scene->made; frame < end; frame++)
    {
        float value = 0.0f;
        for (size_t note = 0; note < CHORD_NOTE_COUNT; note++)
        {
            const double phase = 2.0 * (double)TB_PI * (double)chord_notes[note] * (double)frame /
                                 (double)CHORD_RATE;
            value += (float)sin(phase);
        }
        tb_sound_set_sample(scene->sound, frame, 0, value * CHORD_PEAK / (float)CHORD_NOTE_COUNT);
    }
    scene->made = end;
    *progress = (float)scene->made / (float)CHORD_FRAMES;
    if (scene->made < CHORD_FRAMES)
    {
        return DEMO_LOAD_MORE;
    }
    scene->mixer = demo_mixer(context);
    if (tb_mixer_prepare_clip(scene->mixer, scene->sound, &scene->clip) != TB_SOUND_OK)
    {
        return DEMO_LOAD_FAILED;
    }
    return DEMO_LOAD_DONE;
}

static void chord_enter(demo_context *context, void *state)
{
    chord_scene *const scene = state;
    tb_mixer_play_desc play = TB_MIXER_PLAY_INIT;

    play.bus = TB_MIXER_MUSIC;
    play.loop = true;
    scene->voice = tb_mixer_play(scene->mixer, scene->clip, &play);
    demo_set_clear(context, (tb_vec4){0.05f, 0.03f, 0.07f, 1.0f});
}

static void chord_pause(demo_context *context, void *state)
{
    chord_scene *const scene = state;

    (void)context;
    (void)tb_mixer_fade(scene->mixer, scene->voice, 0.0f, CHORD_FADE_FRAMES);
}

static void chord_resume(demo_context *context, void *state)
{
    chord_scene *const scene = state;

    (void)context;
    (void)tb_mixer_fade(scene->mixer, scene->voice, 1.0f, CHORD_FADE_FRAMES);
}

static void chord_draw(demo_context *context, void *state, const demo_time *time)
{
    (void)state;
    tb_renderer *const renderer = demo_renderer(context);
    const tb_viewport viewport = tb_renderer_viewport(renderer);
    const tb_canvas_view view = tb_canvas_view_viewport(&viewport);
    const tb_vec2 middle = tb_viewport_design_anchor(&viewport, (tb_vec2){0.5f, 0.5f});
    const float across = (float)CHORD_BARS * (CHORD_BAR_WIDTH + CHORD_BAR_GAP) - CHORD_BAR_GAP;
    const double seconds = time->seconds + time->alpha * time->tick_seconds;

    tb_canvas_set_view(renderer, &view);
    for (size_t bar = 0; bar < CHORD_BARS; bar++)
    {
        const float wave = 0.5f + 0.5f * (float)sin(seconds * 1.7 + (double)bar * 0.45) *
                                      (float)sin(seconds * 0.6 + (double)bar * 0.2);
        const float height = CHORD_BAR_HEIGHT * (0.15f + 0.85f * wave);
        const float x = middle.x - across * 0.5f + (float)bar * (CHORD_BAR_WIDTH + CHORD_BAR_GAP);
        tb_canvas_fill_rounded_rect(renderer,
                                    (tb_canvas_rect){x, middle.y - height * 0.5f, CHORD_BAR_WIDTH,
                                                     height},
                                    CHORD_BAR_WIDTH * 0.5f,
                                    (tb_vec4){0.6f + 0.4f * wave, 0.35f, 0.9f, 0.85f});
    }
}

static void chord_leave(demo_context *context, void *state)
{
    chord_scene *const scene = state;

    (void)context;
    (void)tb_mixer_stop(scene->mixer, scene->voice, CHORD_FADE_FRAMES);
}

static void chord_destroy(demo_context *context, void *state)
{
    chord_scene *const scene = state;

    if (scene == NULL)
    {
        return;
    }
    demo_release_clip(context, scene->clip);
    tb_sound_destroy(scene->sound);
    tb_free(scene);
}

const demo_scene demo_scene_quiet_chord = {.create = chord_create,
                                           .load = chord_load,
                                           .enter = chord_enter,
                                           .pause = chord_pause,
                                           .resume = chord_resume,
                                           .draw = chord_draw,
                                           .leave = chord_leave,
                                           .destroy = chord_destroy};
