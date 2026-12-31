/* The courtyard's measurement: the same seconds of the yard drawn with each of
 * a list of settings, the GPU's time for them averaged, and a picture kept of
 * the last frame of each, beside a report. Every setting is seen from the same
 * places with the same things in them, whatever the frame rate. */
#include "courtyard.h"

#include "badger/bitmap.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/render_graph.h"
#include "badger/stream.h"

#define MEASURE_DIRECTORY "courtyard-results"
#define MEASURE_REPORT MEASURE_DIRECTORY "/report.md"
/* Frames drawn before any is measured, for what a setting makes to be made
 * and for the pictures' histories to settle; and frames measured. */
#define MEASURE_SETTLE 150u
#define MEASURE_FRAMES 240u
#define MEASURE_EACH (MEASURE_SETTLE + MEASURE_FRAMES)
/* The seconds a frame moves the yard by, and where they begin. */
#define MEASURE_STEP (1.0 / 120.0)
#define MEASURE_BEGIN 4.0
#define MEASURE_REPORT_CAPACITY 8192u
#define MEASURE_TEXT_CAPACITY 160u

typedef struct measure_setting
{
    const char *name; /* and its picture's */
    courtyard_level ray_tracing;
    courtyard_level dlss;
    courtyard_level upscaling; /* where DLSS is off */
    bool reconstruction;
} measure_setting;

/* Ray tracing off and at each level, DLSS off and at each level, and the two
 * together as the presets have them. */
static const measure_setting measure_settings[] = {
    {"01-rays-off-native", COURTYARD_OFF, COURTYARD_OFF, COURTYARD_OFF, false},
    {"02-rays-off-dlss-low", COURTYARD_OFF, COURTYARD_LOW, COURTYARD_OFF, false},
    {"03-rays-off-dlss-medium", COURTYARD_OFF, COURTYARD_MEDIUM, COURTYARD_OFF, false},
    {"04-rays-off-dlss-high", COURTYARD_OFF, COURTYARD_HIGH, COURTYARD_OFF, false},
    {"05-rays-off-dlss-ultra", COURTYARD_OFF, COURTYARD_ULTRA, COURTYARD_OFF, false},
    {"06-rays-low-dlss-high", COURTYARD_LOW, COURTYARD_HIGH, COURTYARD_OFF, true},
    {"07-rays-medium-dlss-high", COURTYARD_MEDIUM, COURTYARD_HIGH, COURTYARD_OFF, true},
    {"08-rays-high-dlss-high", COURTYARD_HIGH, COURTYARD_HIGH, COURTYARD_OFF, true},
    {"09-rays-ultra-dlss-high", COURTYARD_ULTRA, COURTYARD_HIGH, COURTYARD_OFF, true},
    {"10-rays-ultra-dlss-low", COURTYARD_ULTRA, COURTYARD_LOW, COURTYARD_OFF, true},
    {"11-rays-ultra-dlss-ultra", COURTYARD_ULTRA, COURTYARD_ULTRA, COURTYARD_OFF, true},
    {"12-rays-ultra-dlss-high-engine-denoises", COURTYARD_ULTRA, COURTYARD_HIGH, COURTYARD_OFF,
     false},
    {"13-rays-ultra-native", COURTYARD_ULTRA, COURTYARD_OFF, COURTYARD_OFF, false},
};
#define MEASURE_COUNT (sizeof(measure_settings) / sizeof(measure_settings[0]))

struct courtyard_measure
{
    courtyard_options before; /* what to give back */
    size_t setting;
    uint32_t frame; /* of the setting */
    double sum;     /* of the GPU's seconds */
    double most;
    uint32_t timed; /* frames that had a time */
    size_t length;  /* of the report */
    bool failed;    /* a file could not be written */
    char report[MEASURE_REPORT_CAPACITY];
    char text[MEASURE_TEXT_CAPACITY];
};

/* Keep the frame the renderer captured, under a setting's name. */
static bool measure_write_picture(const tb_renderer *renderer, const char *name)
{
    char path[MEASURE_TEXT_CAPACITY] = {0};
    uint32_t width = 0;
    uint32_t height = 0;
    const uint8_t *const pixels = tb_renderer_captured(renderer, &width, &height);
    const tb_bitmap_png_options png = {.color = TB_BITMAP_PNG_RGB8};
    tb_stream stream = {0};
    bool saved = false;

    (void)tb_fmt_buffer(path, sizeof(path), "%s/%s.png", MEASURE_DIRECTORY, name);
    if (pixels == NULL || tb_stream_open_file(tb_path_from_string(path),
                                              TB_FILE_WRITE | TB_FILE_CREATE | TB_FILE_TRUNCATE,
                                              NULL, &stream) != TB_FS_OK)
    {
        return false;
    }
    tb_bitmap *const bitmap =
        tb_bitmap_create_from(pixels, (size_t)width * height * 4u, width, height,
                              (size_t)width * 4u, TB_BITMAP_BGRA8, NULL);
    saved = tb_bitmap_write_png(bitmap, &png, &stream, NULL) == TB_BITMAP_OK;
    saved = tb_stream_close(&stream) == TB_STREAM_OK && saved;
    tb_bitmap_destroy(bitmap);
    return saved;
}

static bool measure_write_report(const courtyard_measure *measure)
{
    tb_file file = {0};
    size_t written = 0;
    bool saved = false;

    if (tb_file_open(tb_path_from_string(MEASURE_REPORT),
                     TB_FILE_WRITE | TB_FILE_CREATE | TB_FILE_TRUNCATE, &file) != TB_FS_OK)
    {
        return false;
    }
    saved = tb_file_write(&file, measure->report, measure->length, &written) == TB_FS_OK &&
            written == measure->length;
    return tb_file_close(&file) == TB_FS_OK && saved;
}

static void measure_begin_report(tb_host_context *context, courtyard_measure *measure)
{
    tb_rhi_device_info info = TB_ZERO;
    uint32_t width = 0;
    uint32_t height = 0;

    tb_rhi_device_info_of(tb_renderer_device(tb_host_context_renderer(context)), &info);
    tb_renderer_size(tb_host_context_renderer(context), &width, &height);
    measure->length =
        tb_fmt_buffer(measure->report, sizeof(measure->report),
                      "# The courtyard, setting by setting\n\n"
                      "%s, %s. The GPU's time for a frame, over %u frames of the same moments. "
                      "The pictures are of the window, %u x %u.%s\n\n"
                      "| Setting | Drawn at | Upscaled to | Upscaler | GPU, mean | GPU, slowest |\n"
                      "| --- | --- | --- | --- | --- | --- |\n",
                      info.adapter, tb_rhi_backend_name(info.backend), MEASURE_FRAMES, width,
                      height, measure->before.fair ? " The fair is on." : "");
}

/* A row of the report: what ran, which may be less than was asked for. */
static void measure_add_row(const tb_renderer *renderer, courtyard_measure *measure)
{
    const measure_setting *const setting = &measure_settings[measure->setting];
    const double mean = measure->timed > 0 ? measure->sum / (double)measure->timed : 0.0;
    tb_renderer_upscaler_status status = {0};
    const char *upscaler = "none";
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t output_width = COURTYARD_WIDTH;
    uint32_t output_height = COURTYARD_HEIGHT;

    tb_renderer_render_size(renderer, &width, &height);
    if (!measure->before.output_4k)
    {
        tb_renderer_size(renderer, &output_width, &output_height);
    }
    tb_renderer_upscaler_status_of(renderer, &status);
    if (status.running != NULL)
    {
        upscaler = status.denoised ? "DLSS, Ray Reconstruction" : status.running->title;
    }
    else if (setting->dlss != COURTYARD_OFF)
    {
        upscaler = status.why_not.message;
    }
    measure->length +=
        tb_fmt_buffer(measure->report + measure->length, sizeof(measure->report) - measure->length,
                      "| [%s](%s.png) | %u x %u | %u x %u | %s | %.2f ms | %.2f ms |\n",
                      setting->name, setting->name, width, height, output_width, output_height,
                      upscaler, mean * 1000.0, measure->most * 1000.0);
    if (measure->length >= sizeof(measure->report))
    {
        measure->length = sizeof(measure->report) - 1u;
    }
}

courtyard_measure *courtyard_measure_start(tb_host_context *context,
                                           const courtyard_options *options)
{
    courtyard_measure *const measure = (courtyard_measure *)tb_calloc(1, sizeof(*measure));

    measure->before = *options;
    (void)tb_fs_make_directory(tb_path_from_string(MEASURE_DIRECTORY));
    measure_begin_report(context, measure);
    return measure;
}

void courtyard_measure_stop(courtyard_measure *measure, courtyard_options *options)
{
    *options = measure->before;
    options->measuring = false;
    tb_free(measure);
}

/* The setting drawn is done: keep its row and its picture, and go on. */
static void measure_next(tb_host_context *context, courtyard_measure *measure)
{
    const tb_renderer *const renderer = tb_host_context_renderer(context);

    measure_add_row(renderer, measure);
    measure->failed = !measure_write_picture(renderer, measure_settings[measure->setting].name) ||
                      measure->failed;
    measure->setting++;
    measure->frame = 0;
    measure->sum = 0.0;
    measure->most = 0.0;
    measure->timed = 0;
}

bool courtyard_measure_update(tb_host_context *context, courtyard_measure *measure,
                              courtyard_options *options, double *seconds)
{
    tb_renderer *const renderer = tb_host_context_renderer(context);

    if (measure->frame == MEASURE_EACH)
    {
        measure_next(context, measure);
    }
    if (measure->setting == MEASURE_COUNT)
    {
        measure->failed = !measure_write_report(measure) || measure->failed;
        tb_host_context_log(context,
                            measure->failed ? "the measurements could not all be written to %s"
                                            : "the measurements are in %s",
                            MEASURE_DIRECTORY);
        return false;
    }
    if (measure->frame >= MEASURE_SETTLE)
    {
        const double spent = tb_render_graph_gpu_seconds(tb_renderer_graph(renderer));
        measure->sum += spent;
        measure->most = spent > measure->most ? spent : measure->most;
        measure->timed++;
    }
    const measure_setting *const setting = &measure_settings[measure->setting];
    options->ray_tracing = setting->ray_tracing;
    options->dlss = setting->dlss;
    options->upscaling = setting->upscaling;
    options->reconstruction = setting->reconstruction;
    options->shadows = COURTYARD_HIGH;
    options->by_settings = false;
    /* It would hold the frames measured to the display's rate. */
    options->generation = TB_FRAME_GENERATION_OFF;
    options->moving = true;
    options->tour = true;
    *seconds = MEASURE_BEGIN + (double)measure->frame * MEASURE_STEP;
    measure->frame++;
    if (measure->frame == MEASURE_EACH)
    {
        tb_renderer_capture_next_frame(renderer);
    }
    return true;
}

bool courtyard_measure_shows_panel(const courtyard_measure *measure)
{
    /* The picture is of the yard alone, and an upscaler may hold a frame or
     * two of what was over it. */
    return measure->frame + 4u < MEASURE_EACH;
}

const char *courtyard_measure_text(courtyard_measure *measure)
{
    (void)tb_fmt_buffer(measure->text, sizeof(measure->text), "Measuring %u of %u  (M stops)",
                        (uint32_t)measure->setting + 1u, (uint32_t)MEASURE_COUNT);
    return measure->text;
}
