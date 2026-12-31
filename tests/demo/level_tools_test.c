/* What the level editor's panels show, without a GUI: the console's log
 * and command line, the assets and their thumbnails, and the timeline's
 * arithmetic. */
#include "level_assets.h"
#include "level_console.h"
#include "level_timeline.h"

#include "badger/fmt.h"
#include "badger/memory.h"

#include "badger/test.h"

#include <math.h>
#include <string.h>

/* ---------------------------------------------------------------------------
 * The console.
 * ------------------------------------------------------------------------- */

/* Lines are kept with their severities, counted, and shown by a mask of
 * severities and a search that ignores the case of letters. */
TB_TEST(level_console, lines_are_logged_filtered_and_searched)
{
    level_console console = {0};

    level_console_init(&console);
    level_console_log(&console, LEVEL_LOG_INFO, 0.5, "Level loaded");
    level_console_log(&console, LEVEL_LOG_WARNING, 1.0, "Enemy 2 has no path");
    level_console_log(&console, LEVEL_LOG_ERROR, 1.5, "Texture missing: crate.png");
    level_console_log(&console, LEVEL_LOG_DEBUG, 2.0, "");
    TB_TEST_EXPECT_UINT(console.line_count, ==, 4);
    TB_TEST_EXPECT_UINT(console.counts[LEVEL_LOG_WARNING], ==, 1);
    TB_TEST_EXPECT(tb_text_equal(level_console_text(&console, 1), TB_TEXT("Enemy 2 has no path")));
    TB_TEST_EXPECT_UINT(level_console_text(&console, 3).length, ==, 0);
    TB_TEST_EXPECT_UINT(level_console_text(&console, 9).length, ==, 0);
    TB_TEST_EXPECT_STRING(level_severity_name(LEVEL_LOG_ERROR), ==, "Error");
    /* By severity. */
    TB_TEST_EXPECT(level_console_shows(&console, 1, LEVEL_LOG_ALL, TB_TEXT("")));
    TB_TEST_EXPECT(level_console_shows(&console, 1, 1u << LEVEL_LOG_WARNING, TB_TEXT("")));
    TB_TEST_EXPECT(!level_console_shows(&console, 1, 1u << LEVEL_LOG_ERROR, TB_TEXT("")));
    /* By text, anywhere in the line, whatever its case. */
    TB_TEST_EXPECT(level_console_shows(&console, 2, LEVEL_LOG_ALL, TB_TEXT("CRATE")));
    TB_TEST_EXPECT(level_console_shows(&console, 2, LEVEL_LOG_ALL, TB_TEXT("png")));
    TB_TEST_EXPECT(!level_console_shows(&console, 2, LEVEL_LOG_ALL, TB_TEXT("crates")));
    TB_TEST_EXPECT(!level_console_shows(&console, 9, LEVEL_LOG_ALL, TB_TEXT("")));
    /* A line longer than a line holds is cut. */
    char longer[LEVEL_CONSOLE_LINE * 2u] = {0};
    memset(longer, 'x', sizeof(longer) - 1u);
    level_console_log(&console, LEVEL_LOG_INFO, 3.0, longer);
    TB_TEST_EXPECT_UINT(level_console_text(&console, 4).length, ==, LEVEL_CONSOLE_LINE);
    const uint64_t revision = console.revision;
    level_console_clear(&console);
    TB_TEST_EXPECT_UINT(console.line_count, ==, 0);
    TB_TEST_EXPECT_UINT(console.counts[LEVEL_LOG_INFO], ==, 0);
    TB_TEST_EXPECT(console.revision > revision);
    level_console_free(&console);
}

/* A log holds a hundred thousand lines, each found at once; past the most
 * it keeps, the oldest go and the newest stay. */
TB_TEST(level_console, a_log_holds_a_hundred_thousand_lines)
{
    level_console console = {0};
    char line[64] = {0};

    level_console_init(&console);
    for (size_t index = 0; index < 100000; index++)
    {
        (void)tb_fmt_buffer(line, sizeof(line), "line %zu of the log", index);
        level_console_log(&console, (level_severity)(index % 4u), (double)index, line);
    }
    TB_TEST_EXPECT_UINT(console.line_count, ==, 100000);
    TB_TEST_EXPECT_UINT(console.counts[LEVEL_LOG_ERROR], ==, 25000);
    TB_TEST_EXPECT(
        tb_text_equal(level_console_text(&console, 99999), TB_TEXT("line 99999 of the log")));
    TB_TEST_EXPECT(tb_text_equal(level_console_text(&console, 0), TB_TEXT("line 0 of the log")));
    for (size_t index = 100000; index < LEVEL_CONSOLE_MOST_LINES + 10u; index++)
    {
        (void)tb_fmt_buffer(line, sizeof(line), "line %zu of the log", index);
        level_console_log(&console, LEVEL_LOG_INFO, (double)index, line);
    }
    TB_TEST_EXPECT_UINT(console.line_count, <=, LEVEL_CONSOLE_MOST_LINES);
    TB_TEST_EXPECT_UINT(console.line_count, >, LEVEL_CONSOLE_MOST_LINES / 2u);
    (void)tb_fmt_buffer(line, sizeof(line), "line %u of the log",
                        (unsigned)LEVEL_CONSOLE_MOST_LINES + 9u);
    TB_TEST_EXPECT(tb_text_equal(level_console_text(&console, console.line_count - 1u),
                                 tb_text_from_cstr(line)));
    /* The first line kept is whole. */
    TB_TEST_EXPECT(level_console_shows(&console, 0, LEVEL_LOG_ALL, TB_TEXT("of the log")));
    size_t counted = 0;
    for (size_t severity = 0; severity < LEVEL_SEVERITY_COUNT; severity++)
    {
        counted += console.counts[severity];
    }
    TB_TEST_EXPECT_UINT(counted, ==, console.line_count);
    level_console_free(&console);
}

typedef struct ran
{
    size_t calls;
    size_t words;
    char second[32];
} ran;

static void run_add(void *user, const tb_text *words, size_t count)
{
    ran *const seen = (ran *)user;

    seen->calls++;
    seen->words = count;
    if (count > 1)
    {
        (void)tb_fmt_buffer(seen->second, sizeof(seen->second), "%.*s", (int)words[1].length,
                            words[1].bytes);
    }
}

/* A command typed is split into words, logged, remembered and run; one
 * that is not known says so. The commands typed are recalled, older and
 * newer; and a name begun is completed, each Tab the next that fits. */
TB_TEST(level_console, a_command_is_run_remembered_and_completed)
{
    static const level_command commands[] = {
        {.name = "add", .usage = "add <kind>", .help = "Add an actor.", .run = run_add},
        {.name = "clear", .usage = "clear", .help = "Clear the log.", .run = run_add},
        {.name = "close", .usage = "close", .help = "Close.", .run = run_add},
    };
    level_console console = {0};
    tb_text words[LEVEL_CONSOLE_WORDS] = TB_ZERO;
    ran seen = {0};

    level_console_init(&console);
    TB_TEST_EXPECT_UINT(level_console_split(TB_TEXT("  add   enemy  3 "), words), ==, 3);
    TB_TEST_EXPECT(tb_text_equal(words[1], TB_TEXT("enemy")));
    TB_TEST_EXPECT_UINT(level_console_split(TB_TEXT("   "), words), ==, 0);
    TB_TEST_EXPECT_UINT(level_console_split(TB_TEXT("a b c d e f g h i j"), words), ==,
                        LEVEL_CONSOLE_WORDS);

    TB_TEST_EXPECT(level_console_run(&console, commands, 3, "add enemy", 1.0, &seen));
    TB_TEST_EXPECT_UINT(seen.calls, ==, 1);
    TB_TEST_EXPECT_UINT(seen.words, ==, 2);
    TB_TEST_EXPECT_STRING(seen.second, ==, "enemy");
    TB_TEST_EXPECT(tb_text_equal(level_console_text(&console, 0), TB_TEXT("> add enemy")));
    TB_TEST_EXPECT_UINT(console.lines[0].severity, ==, LEVEL_LOG_COMMAND);
    /* One unknown is an error in the log; an empty one is nothing. */
    TB_TEST_EXPECT(!level_console_run(&console, commands, 3, "fly away", 2.0, &seen));
    TB_TEST_EXPECT_UINT(console.lines[console.line_count - 1u].severity, ==, LEVEL_LOG_ERROR);
    TB_TEST_EXPECT(
        level_console_shows(&console, console.line_count - 1u, LEVEL_LOG_ALL, TB_TEXT("\"fly\"")));
    const size_t lines = console.line_count;
    TB_TEST_EXPECT(!level_console_run(&console, commands, 3, "   ", 2.0, &seen));
    TB_TEST_EXPECT_UINT(console.line_count, ==, lines);
    TB_TEST_EXPECT_UINT(seen.calls, ==, 1);

    /* The newest first, then the one before; past the oldest there is
     * none, and past the newest the line is empty again. */
    TB_TEST_EXPECT(level_console_run(&console, commands, 3, "clear", 3.0, &seen));
    TB_TEST_EXPECT(level_console_run(&console, commands, 3, "clear", 3.0, &seen));
    TB_TEST_EXPECT_UINT(console.history_count, ==, 3);
    TB_TEST_EXPECT_STRING(level_console_recall(&console, true), ==, "clear");
    TB_TEST_EXPECT_STRING(level_console_recall(&console, true), ==, "fly away");
    TB_TEST_EXPECT_STRING(level_console_recall(&console, true), ==, "add enemy");
    TB_TEST_EXPECT(level_console_recall(&console, true) == NULL);
    TB_TEST_EXPECT_STRING(level_console_recall(&console, false), ==, "fly away");
    TB_TEST_EXPECT_STRING(level_console_recall(&console, false), ==, "clear");
    TB_TEST_EXPECT_STRING(level_console_recall(&console, false), ==, "");
    TB_TEST_EXPECT_STRING(level_console_recall(&console, false), ==, "");
    /* More than it keeps: the oldest are forgotten. */
    char typed[32] = {0};
    for (size_t index = 0; index < LEVEL_CONSOLE_HISTORY + 5u; index++)
    {
        (void)tb_fmt_buffer(typed, sizeof(typed), "command %zu", index);
        level_console_remember(&console, typed);
    }
    TB_TEST_EXPECT_UINT(console.history_count, ==, LEVEL_CONSOLE_HISTORY);
    TB_TEST_EXPECT_STRING(level_console_recall(&console, true), ==, typed);

    TB_TEST_EXPECT_STRING(level_console_complete(commands, 3, TB_TEXT("a"), TB_TEXT("a")), ==,
                          "add");
    TB_TEST_EXPECT_STRING(level_console_complete(commands, 3, TB_TEXT("CL"), TB_TEXT("cl")), ==,
                          "clear");
    TB_TEST_EXPECT_STRING(level_console_complete(commands, 3, TB_TEXT("cl"), TB_TEXT("clear")), ==,
                          "close");
    /* After the last that fits, the first again. */
    TB_TEST_EXPECT_STRING(level_console_complete(commands, 3, TB_TEXT("cl"), TB_TEXT("close")), ==,
                          "clear");
    TB_TEST_EXPECT(level_console_complete(commands, 3, TB_TEXT("x"), TB_TEXT("x")) == NULL);
    level_console_free(&console);
}

/* ---------------------------------------------------------------------------
 * The assets.
 * ------------------------------------------------------------------------- */

/* The catalog is filtered by folder, by type and by name; a folder shows
 * what the folders in it hold. */
TB_TEST(level_assets, the_catalog_is_shown_through_a_filter)
{
    level_assets assets = {0};

    level_assets_init(&assets, 1000);
    TB_TEST_EXPECT_UINT(assets.count, ==, (size_t)LEVEL_KIND_COUNT + 16u + 1000u);
    TB_TEST_EXPECT_UINT(assets.shown_count, ==, assets.count);
    TB_TEST_EXPECT_STRING(level_folder_name(LEVEL_FOLDER_GENERATED), ==, "Generated");
    TB_TEST_EXPECT_UINT(level_folder_parent(LEVEL_FOLDER_BASIC), ==, LEVEL_FOLDER_MATERIALS);
    TB_TEST_EXPECT(level_folder_parent(LEVEL_FOLDER_ACTORS) == LEVEL_FOLDER_ANY);
    TB_TEST_EXPECT_STRING(level_asset_type_name(LEVEL_ASSET_MATERIAL), ==, "Material");

    const uint64_t revision = assets.revision;
    level_assets_filter(&assets, LEVEL_FOLDER_ACTORS, LEVEL_ASSET_TYPE_COUNT, TB_TEXT(""));
    TB_TEST_EXPECT(assets.revision > revision);
    TB_TEST_EXPECT_UINT(assets.shown_count, ==, LEVEL_KIND_COUNT);
    TB_TEST_EXPECT_STRING(assets.assets[assets.shown[0]].name, ==, "Player");
    level_assets_filter(&assets, LEVEL_FOLDER_MATERIALS, LEVEL_ASSET_TYPE_COUNT, TB_TEXT(""));
    TB_TEST_EXPECT_UINT(assets.shown_count, ==, 1016);
    level_assets_filter(&assets, LEVEL_FOLDER_BASIC, LEVEL_ASSET_TYPE_COUNT, TB_TEXT(""));
    TB_TEST_EXPECT_UINT(assets.shown_count, ==, 16);
    level_assets_filter(&assets, LEVEL_FOLDER_ANY, LEVEL_ASSET_ACTOR, TB_TEXT(""));
    TB_TEST_EXPECT_UINT(assets.shown_count, ==, LEVEL_KIND_COUNT);
    /* "co" is in Cobalt and Coal, whatever its case; and in no actor. */
    level_assets_filter(&assets, LEVEL_FOLDER_BASIC, LEVEL_ASSET_TYPE_COUNT, TB_TEXT("CO"));
    TB_TEST_EXPECT_UINT(assets.shown_count, ==, 2);
    level_assets_filter(&assets, LEVEL_FOLDER_ANY, LEVEL_ASSET_ACTOR, TB_TEXT("co"));
    TB_TEST_EXPECT_UINT(assets.shown_count, ==, 0);
    level_assets_filter(&assets, LEVEL_FOLDER_ANY, LEVEL_ASSET_TYPE_COUNT, TB_TEXT("tint 0042"));
    TB_TEST_EXPECT_UINT(assets.shown_count, ==, 1);
    level_assets_free(&assets);
}

/* Thumbnails are drawn one at a time, in the order they were first wanted:
 * a thousand assets cost what was asked for. Each is a shape in its color
 * over nothing. */
TB_TEST(level_assets, thumbnails_are_drawn_as_they_are_wanted)
{
    level_assets assets = {0};
    uint8_t *const pixels = (uint8_t *)tb_calloc(1, LEVEL_THUMBNAIL_BYTES);
    const size_t middle =
        ((size_t)LEVEL_THUMBNAIL_SIDE / 2u * LEVEL_THUMBNAIL_SIDE + LEVEL_THUMBNAIL_SIDE / 2u) * 4u;

    level_assets_init(&assets, 1000);
    TB_TEST_EXPECT(level_assets_load_next(&assets, pixels) == SIZE_MAX);
    level_assets_want(&assets, 40);
    level_assets_want(&assets, 7);
    level_assets_want(&assets, 40);
    level_assets_want(&assets, assets.count + 5u);
    TB_TEST_EXPECT_UINT(assets.wanted_count, ==, 2);
    TB_TEST_EXPECT_UINT(assets.assets[40].thumbnail, ==, LEVEL_THUMBNAIL_WANTED);
    TB_TEST_EXPECT_UINT(level_assets_load_next(&assets, pixels), ==, 40);
    TB_TEST_EXPECT_UINT(assets.assets[40].thumbnail, ==, LEVEL_THUMBNAIL_READY);
    TB_TEST_EXPECT_UINT(assets.assets[7].thumbnail, ==, LEVEL_THUMBNAIL_WANTED);
    TB_TEST_EXPECT_UINT(level_assets_load_next(&assets, pixels), ==, 7);
    TB_TEST_EXPECT(level_assets_load_next(&assets, pixels) == SIZE_MAX);
    TB_TEST_EXPECT_UINT(assets.ready, ==, 2);
    /* One ready is not asked for again. */
    level_assets_want(&assets, 7);
    TB_TEST_EXPECT_UINT(assets.wanted_count, ==, 0);

    /* A material is a ball: its middle is there, in its color's hue, and
     * its corners are not. */
    const level_asset *const gold = &assets.assets[(size_t)LEVEL_KIND_COUNT + 6u];
    TB_TEST_EXPECT_STRING(gold->name, ==, "Gold");
    level_asset_draw(gold, pixels);
    TB_TEST_EXPECT_UINT(pixels[middle + 3u], ==, 255);
    TB_TEST_EXPECT_UINT(pixels[middle], >, pixels[middle + 2u]);
    TB_TEST_EXPECT_UINT(pixels[3], ==, 0);
    TB_TEST_EXPECT_UINT(pixels[LEVEL_THUMBNAIL_BYTES - 1u], ==, 0);
    /* Every kind of actor has a shape that covers some of it, not all. */
    for (size_t kind = 0; kind < LEVEL_KIND_COUNT; kind++)
    {
        size_t covered = 0;
        level_asset_draw(&assets.assets[kind], pixels);
        for (size_t pixel = 0; pixel < (size_t)LEVEL_THUMBNAIL_SIDE * LEVEL_THUMBNAIL_SIDE; pixel++)
        {
            covered += pixels[pixel * 4u + 3u] > 127 ? 1u : 0u;
        }
        TB_TEST_EXPECT_UINT(covered, >, 300);
        TB_TEST_EXPECT_UINT(covered, <, 3200);
    }
    tb_free(pixels);
    level_assets_free(&assets);
}

/* ---------------------------------------------------------------------------
 * The timeline.
 * ------------------------------------------------------------------------- */

/* A time has a place across the widget and that place has the time, at any
 * zoom and pan; a zoom keeps the time under the mouse there. */
TB_TEST(level_timeline, a_time_and_its_place_are_each_others_inverse)
{
    static const float zooms[] = {0.05f, 0.3f, 1.0f, 4.0f, 17.0f, 40.0f};
    const tb_canvas_rect rect = {40.0f, 300.0f, 900.0f, 200.0f};
    level_timeline timeline = TB_ZERO;

    level_timeline_init(&timeline);
    const tb_canvas_rect keys = level_timeline_keys_rect(&timeline, rect);
    TB_TEST_EXPECT_FLOAT(keys.x, ==, rect.x + timeline.header);
    TB_TEST_EXPECT_FLOAT(keys.y, ==, rect.y + timeline.ruler);
    /* At a zoom of 1, a second is LEVEL_TIMELINE_SECOND units. */
    TB_TEST_EXPECT_FLOAT_NEAR(level_timeline_x(&timeline, rect, 2.0f) -
                                  level_timeline_x(&timeline, rect, 1.0f),
                              LEVEL_TIMELINE_SECOND, 1e-3f);
    for (size_t index = 0; index < sizeof(zooms) / sizeof(zooms[0]); index++)
    {
        timeline.view.zoom = zooms[index];
        timeline.view.origin.x = 37.5f * (float)index;
        for (float time = 0.0f; time < 50.0f; time += 3.7f)
        {
            const float x = level_timeline_x(&timeline, rect, time);
            TB_TEST_EXPECT_FLOAT_NEAR(level_timeline_time(&timeline, rect, x), time, 2e-3f);
        }
        /* A unit of the GUI is the same time anywhere across it. */
        const float one = level_timeline_time(&timeline, rect, keys.x + 101.0f) -
                          level_timeline_time(&timeline, rect, keys.x + 100.0f);
        TB_TEST_EXPECT_FLOAT_NEAR(one, 1.0f / (LEVEL_TIMELINE_SECOND * zooms[index]), 1e-3f);
    }
    /* Zooming about a place keeps its time under it. */
    level_timeline_init(&timeline);
    const float under = level_timeline_time(&timeline, rect, keys.x + 300.0f);
    level_timeline_zoom(&timeline, rect, keys.x + 300.0f, 2.5f);
    TB_TEST_EXPECT_FLOAT_NEAR(timeline.view.zoom, 2.5f, 1e-5f);
    TB_TEST_EXPECT_FLOAT_NEAR(level_timeline_time(&timeline, rect, keys.x + 300.0f), under, 1e-3f);
    level_timeline_zoom(&timeline, rect, keys.x + 300.0f, 1000.0f);
    TB_TEST_EXPECT_FLOAT(timeline.view.zoom, ==, LEVEL_TIMELINE_MOST_ZOOM);
    /* Panning moves what is shown with the mouse, and stops at the start. */
    level_timeline_init(&timeline);
    const float before = level_timeline_x(&timeline, rect, 5.0f);
    level_timeline_pan(&timeline, -120.0f);
    TB_TEST_EXPECT_FLOAT_NEAR(level_timeline_x(&timeline, rect, 5.0f), before - 120.0f, 1e-3f);
    level_timeline_pan(&timeline, 100000.0f);
    TB_TEST_EXPECT_FLOAT(level_timeline_x(&timeline, rect, 0.0f), >, keys.x);
    TB_TEST_EXPECT_FLOAT(level_timeline_x(&timeline, rect, 0.0f), <, keys.x + 20.0f);
    /* The whole of an animation, from end to end. */
    level_timeline_frame(&timeline, rect, 30.0f);
    TB_TEST_EXPECT_FLOAT(level_timeline_x(&timeline, rect, 0.0f), >=, keys.x);
    TB_TEST_EXPECT_FLOAT(level_timeline_x(&timeline, rect, 30.0f), <=, keys.x + keys.width);
    TB_TEST_EXPECT_FLOAT(level_timeline_x(&timeline, rect, 30.0f), >, keys.x + keys.width - 40.0f);
    /* The ruler's labels are far enough apart to read, at 1, 2 or 5. */
    timeline.view.zoom = 1.0f;
    TB_TEST_EXPECT_FLOAT_NEAR(level_timeline_step(&timeline, 70.0f), 1.0f, 1e-5f);
    timeline.view.zoom = 0.1f;
    TB_TEST_EXPECT_FLOAT_NEAR(level_timeline_step(&timeline, 70.0f), 10.0f, 1e-4f);
    timeline.view.zoom = 20.0f;
    TB_TEST_EXPECT_FLOAT_NEAR(level_timeline_step(&timeline, 70.0f), 0.05f, 1e-5f);
}

/* The tracks are the actors with keys and the selected actor, each with
 * its X and Z tracks when it is open; and the key under the mouse is found
 * among thousands, at any zoom. */
TB_TEST(level_timeline, a_key_is_found_under_the_mouse_among_thousands)
{
    enum
    {
        ACTORS = 40,
        KEYS_EACH = 100
    };
    static const float zooms[] = {0.2f, 1.0f, 6.0f, 30.0f};
    static level_world world;
    const tb_canvas_rect rect = {0.0f, 0.0f, 1000.0f, 400.0f};
    level_timeline timeline = TB_ZERO;
    level_track tracks[(size_t)ACTORS * (size_t)LEVEL_CHANNEL_COUNT] = TB_ZERO;
    uint32_t actors[ACTORS] = {0};

    level_world_init_empty(&world);
    level_timeline_init(&timeline);
    for (size_t actor = 0; actor < ACTORS; actor++)
    {
        actors[actor] = level_add_actor(&world, LEVEL_CRATE, 0.0f, 0.0f)->id;
    }
    /* Only the selected actor has a track before any has a key. */
    TB_TEST_EXPECT_UINT(level_timeline_tracks(&timeline, &world, actors[3], tracks, 8), ==, 1);
    TB_TEST_EXPECT_UINT(tracks[0].actor, ==, actors[3]);
    TB_TEST_EXPECT_UINT(level_timeline_tracks(&timeline, &world, 0, tracks, 8), ==, 0);
    /* Every other actor has keys, a quarter of a second apart. */
    for (size_t actor = 0; actor < ACTORS; actor += 2)
    {
        for (size_t key = 0; key < KEYS_EACH; key++)
        {
            (void)level_put_key(&world,
                                TB_TEMPORARY(level_key, .actor = actors[actor],
                                             .time = (float)key * 0.25f, .x = (float)key * 0.1f));
        }
    }
    TB_TEST_EXPECT_UINT(world.key_count, ==, ACTORS / 2 * KEYS_EACH);
    /* Twenty with keys, and the selected one, which has none, in its
     * place among them by its id. */
    size_t count = level_timeline_tracks(&timeline, &world, actors[3], tracks,
                                         sizeof(tracks) / sizeof(tracks[0]));
    TB_TEST_EXPECT_UINT(count, ==, ACTORS / 2 + 1);
    TB_TEST_EXPECT_UINT(tracks[0].actor, ==, actors[0]);
    TB_TEST_EXPECT_UINT(tracks[1].actor, ==, actors[2]);
    TB_TEST_EXPECT_UINT(tracks[2].actor, ==, actors[3]);
    /* Open, an actor has three rows; and no more are written than fit. */
    level_timeline_set_open(&timeline, actors[2], true);
    TB_TEST_EXPECT(level_timeline_is_open(&timeline, actors[2]));
    TB_TEST_EXPECT_UINT(level_timeline_tracks(&timeline, &world, actors[2], tracks, 2), ==,
                        ACTORS / 2 + 2);
    count = level_timeline_tracks(&timeline, &world, actors[2], tracks,
                                  sizeof(tracks) / sizeof(tracks[0]));
    TB_TEST_EXPECT_UINT(count, ==, ACTORS / 2 + 2);
    TB_TEST_EXPECT_UINT(tracks[2].channel, ==, LEVEL_CHANNEL_X);
    TB_TEST_EXPECT_UINT(tracks[3].channel, ==, LEVEL_CHANNEL_Z);
    TB_TEST_EXPECT_UINT(tracks[4].actor, ==, actors[4]);

    /* The key of the fifth row at 7.25 seconds, at each zoom: the mouse on
     * it finds it; half way to the next key finds neither when they are
     * far apart. */
    const uint32_t wanted = level_key_at(&world, actors[4], 7.25f)->id;
    for (size_t index = 0; index < sizeof(zooms) / sizeof(zooms[0]); index++)
    {
        timeline.view.zoom = zooms[index];
        timeline.view.origin.x = 7.25f * LEVEL_TIMELINE_SECOND - 300.0f / zooms[index];
        const float x = level_timeline_x(&timeline, rect, 7.25f);
        const float y = level_timeline_row_y(&timeline, rect, 4) + timeline.row * 0.5f;
        TB_TEST_EXPECT_UINT(level_timeline_row_at(&timeline, rect, y), ==, 4);
        const uint32_t found = level_timeline_key_at(&timeline, rect, &world, tracks, count,
                                                     TB_LITERAL(tb_vec2){x, y});
        const float gap = level_timeline_x(&timeline, rect, 7.5f) - x;
        if (gap > 2.0f * LEVEL_TIMELINE_REACH)
        {
            TB_TEST_EXPECT_UINT(found, ==, wanted);
            TB_TEST_EXPECT_UINT(level_timeline_key_at(&timeline, rect, &world, tracks, count,
                                                      TB_LITERAL(tb_vec2){x + gap * 0.5f, y}),
                                ==, 0);
            /* A little off it is still it. */
            TB_TEST_EXPECT_UINT(level_timeline_key_at(&timeline, rect, &world, tracks, count,
                                                      TB_LITERAL(tb_vec2){x + 3.0f, y}),
                                ==, wanted);
        }
        else
        {
            /* Keys nearer than the mouse's reach: one of them is found. */
            TB_TEST_EXPECT(found != 0);
        }
        /* The row of an actor without keys has none; nor has the ruler,
         * the names, or a row past the last. */
        TB_TEST_EXPECT_UINT(level_timeline_key_at(&timeline, rect, &world, tracks, count,
                                                  TB_LITERAL(tb_vec2){x, rect.y + 4.0f}),
                            ==, 0);
        TB_TEST_EXPECT_UINT(level_timeline_key_at(&timeline, rect, &world, tracks, count,
                                                  TB_LITERAL(tb_vec2){rect.x + 10.0f, y}),
                            ==, 0);
        TB_TEST_EXPECT_UINT(
            level_timeline_key_at(
                &timeline, rect, &world, tracks, count,
                TB_LITERAL(tb_vec2){x, level_timeline_row_y(&timeline, rect, count + 3u)}),
            ==, 0);
    }
    TB_TEST_EXPECT(level_timeline_row_at(&timeline, rect, rect.y + 2.0f) == SIZE_MAX);
    /* Scrolled down a row, the same place is the next row. */
    timeline.scroll = timeline.row;
    TB_TEST_EXPECT_UINT(
        level_timeline_row_at(&timeline, rect, rect.y + timeline.ruler + timeline.row * 0.5f), ==,
        1);
    /* Folded shut again; and more open than it keeps shuts the first. */
    level_timeline_set_open(&timeline, actors[2], false);
    TB_TEST_EXPECT(!level_timeline_is_open(&timeline, actors[2]));
    for (uint32_t actor = 1; actor <= LEVEL_TIMELINE_MOST_OPEN + 1u; actor++)
    {
        level_timeline_set_open(&timeline, actor, true);
    }
    TB_TEST_EXPECT(!level_timeline_is_open(&timeline, 1));
    TB_TEST_EXPECT(level_timeline_is_open(&timeline, LEVEL_TIMELINE_MOST_OPEN + 1u));
    level_world_free(&world);
}
