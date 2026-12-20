/* A scene's context: what the host gives it, the demo's files, the mixer
 * opened when first asked for, and the requests a scene makes of the host. */
#include "host_context.h"

#include "badger/assert.h"
#include "badger/audio_device.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/math.h"
#include "badger/memory.h"
#include "badger/path.h"
#include "badger/str.h"

#include <stdarg.h>

/* The mixer's format, and how many voices it plays at once. */
#define TB_HOST_AUDIO_RATE 48000u
#define TB_HOST_AUDIO_CHANNELS 2u
#define TB_HOST_AUDIO_VOICES 32u

/* The frames of a block mixed to nothing without a device. */
#define TB_HOST_SILENT_FRAMES 256u

/* Blocks mixed at exit, at most: more than a second, longer than a stop's
 * fade. */
#define TB_HOST_SILENT_PASSES 200u

/* Bytes of a demo's directory. */
#define TB_HOST_PATH_CAPACITY 4096

/* The field of view a scene's camera starts with, in degrees down. */
#define TB_HOST_DEFAULT_FOV 60.0f

/* What is behind everything until a scene says otherwise. */
static const tb_vec4 tb_host_default_clear = {0.06f, 0.06f, 0.08f, 1.0f};

struct tb_host_context
{
    tb_host_context_desc desc;
    const tb_host_entry *entry; /* NULL between scenes. */
    tb_vfs *files;              /* The demo's; NULL between scenes. */
    tb_camera camera;
    tb_vec4 clear;
    bool whole_window;
    bool return_asked;
    /* The audio, opened at the first tb_host_context_mixer(). */
    bool audio_tried;
    tb_mixer *mixer;
    tb_audio_system *audio;
    tb_audio_device *device;
    tb_mixer_clip **released; /* Waiting for their voices; grows as it must. */
    size_t released_count;
    size_t released_capacity;
    float silence[TB_HOST_SILENT_FRAMES * TB_HOST_AUDIO_CHANNELS];
};

tb_host_context *tb_host_context_create(const tb_host_context_desc *desc)
{
    tb_host_context *const context = tb_calloc(1, sizeof(*context));

    TB_ASSERT(desc->name != NULL && desc->engine != NULL);
    context->desc = *desc;
    context->camera = tb_camera_perspective(tb_radians(TB_HOST_DEFAULT_FOV));
    context->clear = tb_host_default_clear;
    return context;
}

void tb_host_context_destroy(tb_host_context *context)
{
    if (context == NULL)
    {
        return;
    }
    tb_host_context_end(context);
    tb_audio_device_close(context->device);
    context->device = NULL;
    tb_audio_system_close(context->audio);
    /* With the device closed, blocks mixed here take the last stops and
     * their fades, and the clips are let go. */
    for (size_t pass = 0; pass < TB_HOST_SILENT_PASSES && context->released_count > 0; pass++)
    {
        tb_host_context_collect(context);
    }
    for (size_t index = 0; index < context->released_count; index++)
    {
        /* coverage-off: only a voice that outlives its stop holds a clip here */
        if (!tb_mixer_clip_destroy(context->released[index]))
        {
            (void)tb_fmt_print_error("%s: a clip was still playing at exit\n", context->desc.name);
        }
        /* coverage-on */
    }
    tb_free(context->released);
    tb_mixer_destroy(context->mixer);
    tb_free(context);
}

/* Mount <directory>/<name> at the root of the demo's files, when there is
 * such a directory. */
static void tb_host_context_mount(tb_host_context *context, const char *directory, int priority)
{
    char joined[TB_HOST_PATH_CAPACITY] = {0};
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

void tb_host_context_begin(tb_host_context *context, const tb_host_entry *entry)
{
    tb_host_context_end(context);
    context->entry = entry;
    context->files = tb_vfs_create(NULL);
    tb_host_context_mount(context, context->desc.files_directory, 0);
    if (entry->source_files != NULL && entry->source_files[0] != '\0')
    {
        (void)tb_vfs_mount_directory(context->files, "", 0, entry->source_files, 1);
    }
    context->camera = tb_camera_perspective(tb_radians(TB_HOST_DEFAULT_FOV));
    context->clear = tb_host_default_clear;
    context->whole_window = false;
    context->return_asked = false;
}

void tb_host_context_end(tb_host_context *context)
{
    tb_vfs_destroy(context->files);
    context->files = NULL;
    context->entry = NULL;
    context->whole_window = false;
    context->return_asked = false;
}

bool tb_host_context_take_return(tb_host_context *context)
{
    const bool asked = context->return_asked;

    context->return_asked = false;
    return asked;
}

const tb_camera *tb_host_context_camera(const tb_host_context *context)
{
    return &context->camera;
}

tb_vec4 tb_host_context_clear(const tb_host_context *context)
{
    return context->clear;
}

bool tb_host_context_whole_window(const tb_host_context *context)
{
    return context->whole_window;
}

void tb_host_context_release_clip(tb_host_context *context, tb_mixer_clip *clip)
{
    if (clip == NULL)
    {
        return;
    }
    if (tb_mixer_clip_destroy(clip))
    {
        return;
    }
    if (context->released_count == context->released_capacity)
    {
        context->released_capacity =
            context->released_capacity == 0 ? 16 : context->released_capacity * 2;
        context->released = tb_realloc_array(context->released, context->released_capacity,
                                             sizeof(*context->released));
    }
    context->released[context->released_count] = clip;
    context->released_count++;
}

void tb_host_context_collect(tb_host_context *context)
{
    size_t kept = 0;

    if (context->mixer != NULL && context->device == NULL)
    {
        tb_mixer_render(context->mixer, context->silence, TB_HOST_SILENT_FRAMES,
                        TB_HOST_AUDIO_CHANNELS);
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

tb_mixer *tb_host_context_mixer_if_open(tb_host_context *context)
{
    return context->mixer;
}

/* ---------------------------------------------------------------------------
 * What a scene calls.
 * ------------------------------------------------------------------------- */

tb_renderer *tb_host_context_renderer(tb_host_context *context)
{
    return context->desc.renderer;
}

tb_window *tb_host_context_window(tb_host_context *context)
{
    return context->desc.window;
}

tb_window_system *tb_host_context_window_system(tb_host_context *context)
{
    return context->desc.system;
}

tb_settings *tb_host_context_settings(tb_host_context *context)
{
    return context->desc.settings;
}

const tb_engine_settings *tb_host_context_engine_settings(tb_host_context *context)
{
    return context->desc.engine;
}

tb_gamepad_system *tb_host_context_gamepads(tb_host_context *context)
{
    return context->desc.gamepads;
}

const tb_font_catalog *tb_host_context_fonts(tb_host_context *context)
{
    return context->desc.fonts;
}

tb_vfs *tb_host_context_files(tb_host_context *context)
{
    if (context->files == NULL)
    {
        context->files = tb_vfs_create(NULL);
    }
    return context->files;
}

const tb_host_entry *tb_host_context_entry(tb_host_context *context)
{
    return context->entry;
}

const tb_host_launch *tb_host_context_launch(tb_host_context *context)
{
    return &context->desc.launch;
}

void tb_host_context_set_camera(tb_host_context *context, const tb_camera *camera)
{
    context->camera = *camera;
}

void tb_host_context_set_clear(tb_host_context *context, tb_vec4 color)
{
    context->clear = color;
}

void tb_host_context_set_whole_window(tb_host_context *context, bool whole)
{
    context->whole_window = whole;
}

const char *tb_host_context_name(const tb_host_context *context)
{
    return context->desc.name;
}

void tb_host_context_return_home(tb_host_context *context)
{
    context->return_asked = true;
}

void tb_host_context_log(tb_host_context *context, const char *format, ...)
{
    va_list arguments;

    if (context->desc.quiet)
    {
        return;
    }
    va_start(arguments, format);
    (void)tb_fmt_print("%s: %s: ", context->desc.name,
                       context->entry != NULL ? context->entry->name : "host");
    (void)tb_fmt_vprint(format, arguments);
    (void)tb_fmt_print("\n");
    va_end(arguments);
}

/* Open the output device for the mixer, as the settings name it. Without
 * one, the mixer plays to nothing, and the scene goes on. */
static void tb_host_context_open_audio(tb_host_context *context, const tb_audio_format *format)
{
    tb_audio_device_error error = TB_AUDIO_DEVICE_ERROR_INIT;
    char device_id[TB_AUDIO_DEVICE_ID_CAPACITY] = {0};

    (void)tb_setting_text(context->desc.engine->audio.output_device, device_id, sizeof(device_id));
    const tb_audio_device_desc desc = {.device_id = device_id,
                                       .format = *format,
                                       .render = tb_mixer_render,
                                       .context = context->mixer,
                                       .stream_name = context->desc.name};
    if (tb_audio_system_open(&context->audio, &error) != TB_AUDIO_DEVICE_OK ||
        tb_audio_device_open(context->audio, &desc, &context->device, &error) != TB_AUDIO_DEVICE_OK)
    {
        (void)tb_fmt_print_error("%s: no audio: %s\n", context->desc.name, error.message);
        return;
    }
    tb_audio_device_start(context->device);
}

tb_mixer *tb_host_context_mixer(tb_host_context *context)
{
    const tb_audio_format format = {.sample_rate = TB_HOST_AUDIO_RATE,
                                    .channels = TB_HOST_AUDIO_CHANNELS};

    if (context->mixer != NULL)
    {
        return context->mixer;
    }
    context->mixer = tb_mixer_create(&format, TB_HOST_AUDIO_VOICES, NULL);
    tb_mixer_apply_settings(context->mixer, context->desc.engine, true);
    if (context->desc.audio && !context->audio_tried)
    {
        context->audio_tried = true;
        tb_host_context_open_audio(context, &format);
    }
    return context->mixer;
}
