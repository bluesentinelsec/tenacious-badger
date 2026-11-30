/* A scene's context: what the host gives it, the demo's files, the mixer
 * opened when first asked for, and the requests a scene makes of the host. */
#include "demo_context.h"

#include "badger/audio_device.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/math.h"
#include "badger/memory.h"
#include "badger/path.h"
#include "badger/str.h"

#include <stdarg.h>

/* The mixer's format, and how many voices it plays at once. */
#define DEMO_AUDIO_RATE 48000u
#define DEMO_AUDIO_CHANNELS 2u
#define DEMO_AUDIO_VOICES 32u

/* The most clips waiting to be released, and the frames of a block mixed
 * to nothing without a device. */
#define DEMO_MOST_RELEASED 64u
#define DEMO_SILENT_FRAMES 256u

/* Blocks mixed at exit, at most: more than a second, longer than a stop's
 * fade. */
#define DEMO_SILENT_PASSES 200u

/* Bytes of a demo's directory. */
#define DEMO_PATH_CAPACITY 4096

/* The field of view a scene's camera starts with, in degrees down. */
#define DEMO_DEFAULT_FOV 60.0f

/* What is behind everything until a scene says otherwise. */
static const tb_vec4 demo_default_clear = {0.06f, 0.06f, 0.08f, 1.0f};

struct demo_context
{
    demo_context_desc desc;
    const demo_entry *entry; /* NULL between scenes. */
    tb_vfs *files;           /* The demo's; NULL between scenes. */
    tb_camera camera;
    tb_vec4 clear;
    bool whole_window;
    bool return_asked;
    /* The audio, opened at the first demo_mixer(). */
    bool audio_tried;
    tb_mixer *mixer;
    tb_audio_system *audio;
    tb_audio_device *device;
    tb_mixer_clip *released[DEMO_MOST_RELEASED]; /* Waiting for their voices. */
    size_t released_count;
    float silence[DEMO_SILENT_FRAMES * DEMO_AUDIO_CHANNELS];
};

demo_context *demo_context_create(const demo_context_desc *desc)
{
    demo_context *const context = tb_calloc(1, sizeof(*context));

    context->desc = *desc;
    context->camera = tb_camera_perspective(tb_radians(DEMO_DEFAULT_FOV));
    context->clear = demo_default_clear;
    return context;
}

void demo_context_destroy(demo_context *context)
{
    if (context == NULL)
    {
        return;
    }
    demo_context_end(context);
    tb_audio_device_close(context->device);
    context->device = NULL;
    tb_audio_system_close(context->audio);
    /* With the device closed, blocks mixed here take the last stops and
     * their fades, and the clips are let go. */
    for (size_t pass = 0; pass < DEMO_SILENT_PASSES && context->released_count > 0; pass++)
    {
        demo_context_collect(context);
    }
    for (size_t index = 0; index < context->released_count; index++)
    {
        /* coverage-off: only a voice that outlives its stop holds a clip here */
        if (!tb_mixer_clip_destroy(context->released[index]))
        {
            (void)tb_fmt_print_error("badger-demo: a clip was still playing at exit\n");
        }
        /* coverage-on */
    }
    tb_mixer_destroy(context->mixer);
    tb_free(context);
}

/* Mount <directory>/<name> at the root of the demo's files, when there is
 * such a directory. */
static void demo_context_mount(demo_context *context, const char *directory, int priority)
{
    char joined[DEMO_PATH_CAPACITY] = {0};
    size_t required = 0;
    const char *const name = context->entry->name;

    if (directory == NULL)
    {
        return;
    }
    if (tb_path_join(tb_fs_native_style(), (tb_path_view){directory, tb_str_length(directory)},
                     (tb_path_view){name, tb_str_length(name)}, joined, sizeof(joined),
                     &required) != TB_PATH_OK)
    {
        return;
    }
    (void)tb_vfs_mount_directory(context->files, "", 0, joined, priority);
}

void demo_context_begin(demo_context *context, const demo_entry *entry)
{
    demo_context_end(context);
    context->entry = entry;
    context->files = tb_vfs_create(NULL);
    demo_context_mount(context, context->desc.files_directory, 0);
    if (entry->source_files != NULL && entry->source_files[0] != '\0')
    {
        (void)tb_vfs_mount_directory(context->files, "", 0, entry->source_files, 1);
    }
    context->camera = tb_camera_perspective(tb_radians(DEMO_DEFAULT_FOV));
    context->clear = demo_default_clear;
    context->whole_window = false;
    context->return_asked = false;
}

void demo_context_end(demo_context *context)
{
    tb_vfs_destroy(context->files);
    context->files = NULL;
    context->entry = NULL;
    context->whole_window = false;
    context->return_asked = false;
}

bool demo_context_take_return(demo_context *context)
{
    const bool asked = context->return_asked;

    context->return_asked = false;
    return asked;
}

const tb_camera *demo_context_camera(const demo_context *context)
{
    return &context->camera;
}

tb_vec4 demo_context_clear(const demo_context *context)
{
    return context->clear;
}

bool demo_context_whole_window(const demo_context *context)
{
    return context->whole_window;
}

void demo_release_clip(demo_context *context, tb_mixer_clip *clip)
{
    if (clip == NULL)
    {
        return;
    }
    if (tb_mixer_clip_destroy(clip))
    {
        return;
    }
    /* coverage-off: a scene releases more clips at once than the host keeps */
    if (context->released_count >= DEMO_MOST_RELEASED)
    {
        (void)tb_fmt_print_error("badger-demo: too many clips playing to release one\n");
        return;
    }
    /* coverage-on */
    context->released[context->released_count] = clip;
    context->released_count++;
}

void demo_context_collect(demo_context *context)
{
    size_t kept = 0;

    if (context->mixer != NULL && context->device == NULL)
    {
        tb_mixer_render(context->mixer, context->silence, DEMO_SILENT_FRAMES, DEMO_AUDIO_CHANNELS);
    }
    for (size_t index = 0; index < context->released_count; index++)
    {
        if (!tb_mixer_clip_destroy(context->released[index]))
        {
            context->released[kept] = context->released[index];
            kept++;
        }
    }
    context->released_count = kept;
}

tb_mixer *demo_context_mixer_if_open(demo_context *context)
{
    return context->mixer;
}

/* ---------------------------------------------------------------------------
 * What a scene calls.
 * ------------------------------------------------------------------------- */

tb_renderer *demo_renderer(demo_context *context)
{
    return context->desc.renderer;
}

tb_window *demo_window(demo_context *context)
{
    return context->desc.window;
}

tb_window_system *demo_window_system(demo_context *context)
{
    return context->desc.system;
}

tb_settings *demo_settings(demo_context *context)
{
    return context->desc.settings;
}

const tb_engine_settings *demo_engine_settings(demo_context *context)
{
    return context->desc.engine;
}

tb_gamepad_system *demo_gamepads(demo_context *context)
{
    return context->desc.gamepads;
}

const tb_font_catalog *demo_fonts(demo_context *context)
{
    return context->desc.fonts;
}

tb_vfs *demo_files(demo_context *context)
{
    if (context->files == NULL)
    {
        context->files = tb_vfs_create(NULL);
    }
    return context->files;
}

const demo_entry *demo_entry_of(demo_context *context)
{
    return context->entry;
}

const demo_launch *demo_launch_of(demo_context *context)
{
    return &context->desc.launch;
}

void demo_set_camera(demo_context *context, const tb_camera *camera)
{
    context->camera = *camera;
}

void demo_set_clear(demo_context *context, tb_vec4 color)
{
    context->clear = color;
}

void demo_set_whole_window(demo_context *context, bool whole)
{
    context->whole_window = whole;
}

void demo_return_to_host(demo_context *context)
{
    context->return_asked = true;
}

void demo_log(demo_context *context, const char *format, ...)
{
    va_list arguments;

    if (context->desc.quiet)
    {
        return;
    }
    va_start(arguments, format);
    (void)tb_fmt_print("badger-demo: %s: ", context->entry != NULL ? context->entry->name : "host");
    (void)tb_fmt_vprint(format, arguments);
    (void)tb_fmt_print("\n");
    va_end(arguments);
}

/* Open the output device for the mixer, as the settings name it. Without
 * one, the mixer plays to nothing, and the scene goes on. */
static void demo_context_open_audio(demo_context *context, const tb_audio_format *format)
{
    tb_audio_device_error error = TB_AUDIO_DEVICE_ERROR_INIT;
    char device_id[TB_AUDIO_DEVICE_ID_CAPACITY] = {0};

    (void)tb_setting_text(context->desc.engine->audio.output_device, device_id, sizeof(device_id));
    const tb_audio_device_desc desc = {.device_id = device_id,
                                       .format = *format,
                                       .render = tb_mixer_render,
                                       .context = context->mixer,
                                       .stream_name = "badger-demo"};
    if (tb_audio_system_open(&context->audio, &error) != TB_AUDIO_DEVICE_OK ||
        tb_audio_device_open(context->audio, &desc, &context->device, &error) != TB_AUDIO_DEVICE_OK)
    {
        (void)tb_fmt_print_error("badger-demo: no audio: %s\n", error.message);
        return;
    }
    tb_audio_device_start(context->device);
}

tb_mixer *demo_mixer(demo_context *context)
{
    const tb_audio_format format = {.sample_rate = DEMO_AUDIO_RATE,
                                    .channels = DEMO_AUDIO_CHANNELS};

    if (context->mixer != NULL)
    {
        return context->mixer;
    }
    context->mixer = tb_mixer_create(&format, DEMO_AUDIO_VOICES);
    tb_mixer_apply_settings(context->mixer, context->desc.engine, true);
    if (context->desc.audio && !context->audio_tried)
    {
        context->audio_tried = true;
        demo_context_open_audio(context, &format);
    }
    return context->mixer;
}
