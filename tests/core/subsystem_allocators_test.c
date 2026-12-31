/* Subsystems that each take an allocator, alive at once with an allocator
 * each: a GUI, a job scheduler, an input, a mixer and a data registry. The
 * work of one moves its own allocator's counts and no other's, each gives
 * back what it took whatever the order they go in, and no block of one is
 * ever resized or released through another's allocator, which the
 * allocators would report: they check the owner of every block they are
 * handed. This is what "a default replaced on its own" means for memory. */
#include "badger/data.h"
#include "badger/input.h"
#include "badger/jobs.h"
#include "badger/mixer.h"
#include "badger/platform.h"

#include "../gui/gui_fixture.h"
#include "badger/test.h"
#include "counting_allocator.h"

#include <stddef.h>

#define SUBSYSTEMS 5
#define JOBS 2000u

enum
{
    OF_GUI,
    OF_JOBS,
    OF_INPUT,
    OF_MIXER,
    OF_DATA
};

/* The blocks each allocator has supplied so far. */
typedef struct made_counts
{
    size_t made[SUBSYSTEMS];
} made_counts;

static made_counts read_counts(tb_counting_allocator *const *counting)
{
    made_counts counts = {0};

    for (size_t index = 0; index < SUBSYSTEMS; index++)
    {
        counts.made[index] = tb_counting_allocator_made(counting[index]);
    }
    return counts;
}

/* Whether, since `before`, only the allocator of one subsystem supplied
 * blocks, and that one did. */
static bool only_moved(tb_counting_allocator *const *counting, const made_counts *before,
                       size_t which)
{
    const made_counts now = read_counts(counting);
    bool only = now.made[which] > before->made[which];

    for (size_t index = 0; index < SUBSYSTEMS; index++)
    {
        if (index != which && now.made[index] != before->made[index])
        {
            only = false;
        }
    }
    return only;
}

static void count_one(void *argument)
{
    (void)tb_platform_atomic_size_add((tb_platform_atomic_size *)argument, 1);
}

TB_TEST(subsystem_allocators, subsystems_with_an_allocator_each_keep_their_memory_apart)
{
    const tb_audio_format mono = {.sample_rate = 8000, .channels = 1};
    tb_counting_allocator jobs_counting = TB_ZERO;
    tb_counting_allocator input_counting = TB_ZERO;
    tb_counting_allocator mixer_counting = TB_ZERO;
    tb_counting_allocator data_counting = TB_ZERO;
    const tb_allocator jobs_allocator = tb_counting_allocator_start(&jobs_counting);
    const tb_allocator input_allocator = tb_counting_allocator_start(&input_counting);
    const tb_allocator mixer_allocator = tb_counting_allocator_start(&mixer_counting);
    const tb_allocator data_allocator = tb_counting_allocator_start(&data_counting);
    tb_platform_atomic_size ran = {0};
    gui_fixture gui = {0};

    /* The GUI's allocator is its fixture's. */
    gui_fixture_open(&gui, 1.0f);
    tb_counting_allocator *const counting[SUBSYSTEMS] = {
        &gui.memory, &jobs_counting, &input_counting, &mixer_counting, &data_counting};
    tb_jobs *const jobs = tb_jobs_create(
        TB_TEMPORARY(tb_jobs_options, .worker_count = 2, .allocator = &jobs_allocator));
    tb_input *const input =
        tb_input_create(TB_TEMPORARY(tb_input_options, .allocator = &input_allocator));
    tb_mixer *const mixer = tb_mixer_create(&mono, 4, &mixer_allocator);
    tb_data_registry *const registry = tb_data_registry_create(&data_allocator);
    TB_TEST_REQUIRE_POINTER(mixer, !=, NULL);

    made_counts before = read_counts(counting);
    for (int index = 0; index < 50; index++)
    {
        (void)tb_grid(
            tb_label(tb_gui_root(gui.gui), TB_TEMPORARY(tb_label_desc, .text = "A label")),
            TB_TEMPORARY(tb_grid_options, .row = index));
    }
    gui_update(&gui);
    TB_TEST_EXPECT(only_moved(counting, &before, OF_GUI));

    before = read_counts(counting);
    for (size_t index = 0; index < JOBS; index++)
    {
        (void)tb_jobs_run(jobs, count_one, &ran);
    }
    tb_jobs_wait_all(jobs);
    TB_TEST_EXPECT_UINT(tb_platform_atomic_size_load(&ran), ==, JOBS);
    TB_TEST_EXPECT(only_moved(counting, &before, OF_JOBS));

    before = read_counts(counting);
    const tb_input_action jump = tb_input_create_action(
        input, TB_TEMPORARY(tb_input_action_desc, .name = "jump", .type = TB_INPUT_VALUE_BOOL));
    const tb_input_context gameplay = tb_input_create_context(input, "gameplay");
    tb_input_context_map(
        input, gameplay,
        TB_TEMPORARY(tb_input_mapping_desc, .action = jump, .key = TB_INPUT_KEY_SPACE));
    tb_input_add_context(tb_input_player_at(input, 0), gameplay, 0);
    tb_input_tick(input, 0.1);
    TB_TEST_EXPECT(only_moved(counting, &before, OF_INPUT));

    before = read_counts(counting);
    tb_mixer_stream *const stream = tb_mixer_stream_create(mixer, 8000, 64);
    TB_TEST_REQUIRE_POINTER(stream, !=, NULL);
    TB_TEST_EXPECT(only_moved(counting, &before, OF_MIXER));

    before = read_counts(counting);
    TB_TEST_REQUIRE_UINT(tb_data_register_engine(registry), ==, TB_DATA_OK);
    TB_TEST_EXPECT(only_moved(counting, &before, OF_DATA));

    /* They go in another order than they came, each giving back its own. */
    tb_input_destroy(input);
    TB_TEST_EXPECT_UINT(tb_counting_allocator_live(&input_counting), ==, 0);
    TB_TEST_EXPECT_UINT(tb_counting_allocator_live(&jobs_counting), >, 0);
    TB_TEST_EXPECT_UINT(tb_counting_allocator_live(&gui.memory), >, 0);
    tb_data_registry_destroy(registry);
    TB_TEST_EXPECT_UINT(tb_counting_allocator_live(&data_counting), ==, 0);
    TB_TEST_EXPECT(tb_mixer_stream_destroy(stream));
    tb_mixer_destroy(mixer);
    TB_TEST_EXPECT_UINT(tb_counting_allocator_live(&mixer_counting), ==, 0);
    tb_jobs_destroy(jobs);
    TB_TEST_EXPECT_UINT(tb_counting_allocator_live(&jobs_counting), ==, 0);
    TB_TEST_EXPECT_STRING(tb_counting_allocator_violation(&jobs_counting), ==, "none");
    TB_TEST_EXPECT_STRING(tb_counting_allocator_violation(&input_counting), ==, "none");
    TB_TEST_EXPECT_STRING(tb_counting_allocator_violation(&mixer_counting), ==, "none");
    TB_TEST_EXPECT_STRING(tb_counting_allocator_violation(&data_counting), ==, "none");
    /* The GUI last: its fixture checks its allocator as it closes. */
    gui_fixture_close(&gui);
}
