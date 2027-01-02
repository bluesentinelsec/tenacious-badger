/* What MIDI costs: a message from a port to the events of an instrument, and a file of a long piece
 * read and written. Operations are messages, and notes. */
#include "tb_bench.h"

#include "badger/midi_file.h"
#include "badger/midi_map.h"
#include "badger/midi_port.h"

typedef struct midi_bench_state
{
    tb_midi_system *midi;
    tb_midi_input *input;
    tb_midi_map *map;
    size_t messages;
    tb_sequence *piece;
    tb_stream file;
} midi_bench_state;

static void run_messages(void *context)
{
    const midi_bench_state *const state = (const midi_bench_state *)context;
    uint64_t given = 0;
    for (size_t index = 0; index < state->messages; index += 2)
    {
        const uint8_t key = (uint8_t)(index / 2 % 128);
        const tb_midi_message on = tb_midi_note_on(0, key, 100);
        const tb_midi_message off = tb_midi_note_off(0, key);
        tb_midi_message message = {.kind = TB_MIDI_CLOCK};
        tb_music_event events[TB_MIDI_MAP_MOST_EVENTS];
        (void)tb_midi_virtual_play(state->midi, "Keys", &on);
        (void)tb_midi_virtual_play(state->midi, "Keys", &off);
        while (tb_midi_input_take(state->input, &message))
        {
            given += tb_midi_map_take(state->map, &message, 0, events, TB_MIDI_MAP_MOST_EVENTS);
        }
    }
    tb_bench_keep(given);
}

static void run_read(void *context)
{
    const midi_bench_state *const state = (const midi_bench_state *)context;
    size_t length = 0;
    tb_sequence *piece = NULL;
    const void *const bytes = tb_stream_buffer_bytes(&state->file, &length);
    (void)tb_midi_file_read(bytes, length, NULL, &piece, NULL);
    tb_bench_keep((uint64_t)(piece != NULL));
    tb_sequence_destroy(piece);
}

static void run_write(void *context)
{
    const midi_bench_state *const state = (const midi_bench_state *)context;
    tb_stream stream = {0};
    (void)tb_stream_open_buffer(NULL, &stream);
    tb_bench_keep((uint64_t)tb_midi_file_write(state->piece, &stream, NULL));
    tb_stream_close(&stream);
}

void tb_bench_midi(tb_bench *bench)
{
    midi_bench_state state = {.midi = NULL};
    if (!tb_bench_wants(bench, "midi"))
    {
        return;
    }
    const size_t notes = tb_bench_size(bench, 50000);
    state.messages = tb_bench_size(bench, 20000);
    state.midi = tb_midi_system_create_virtual(NULL);
    state.map = tb_midi_map_create(NULL, NULL);
    (void)tb_midi_virtual_add(state.midi, TB_MIDI_INPUT, "Keys");
    (void)tb_midi_input_open(state.midi, NULL, &state.input, NULL);
    state.piece = tb_sequence_create(NULL);
    (void)tb_sequence_add_track(state.piece, "track", NULL);
    for (size_t index = 0; index < notes; index++)
    {
        const tb_sequence_note note = {.at = tb_sequence_time((int64_t)index, 12),
                                       .length = tb_sequence_time(1, 8),
                                       .note = (float)(40 + index % 40),
                                       .velocity = 0.5f};
        (void)tb_sequence_add_note(state.piece, 0, &note);
    }
    (void)tb_stream_open_buffer(NULL, &state.file);
    (void)tb_midi_file_write(state.piece, &state.file, NULL);
    const tb_bench_case cases[] = {
        {.name = "message to events",
         .variant = "virtual port",
         .operations = (double)state.messages,
         .run = run_messages,
         .context = &state},
        {.name = "read a file",
         .variant = "notes",
         .operations = (double)notes,
         .run = run_read,
         .context = &state},
        {.name = "write a file",
         .variant = "notes",
         .operations = (double)notes,
         .run = run_write,
         .context = &state},
    };
    for (size_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index++)
    {
        tb_bench_measure(bench, "midi", &cases[index], 1);
    }
    tb_stream_close(&state.file);
    tb_sequence_destroy(state.piece);
    tb_midi_input_close(state.input);
    tb_midi_map_destroy(state.map);
    tb_midi_system_close(state.midi);
}
