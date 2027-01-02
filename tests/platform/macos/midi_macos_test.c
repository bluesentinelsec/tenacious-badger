/* Core MIDI with no device: this test makes a source and a destination of its own, as another
 * program would, and the engine finds them, opens them, hears the one and plays the other. */
#include "badger/midi_port.h"

#include "badger/test.h"

#include "badger/language.h"
#include "badger/library.h"
#include "badger/platform.h"
#include "badger/str.h"

#include <string.h>

#define UTF8 0x08000100u
#define SOURCE_NAME "badger test keys"
#define DESTINATION_NAME "badger test synth"

typedef void packets_read(const void *packets, void *context, void *connection);

typedef struct other_program
{
    tb_library *midi;
    tb_library *foundation;
    int32_t (*client_create)(const void *name, void *notify, void *context, uint32_t *client);
    int32_t (*client_dispose)(uint32_t client);
    int32_t (*source_create)(uint32_t client, const void *name, uint32_t *source);
    int32_t (*destination_create)(uint32_t client, const void *name, packets_read *read,
                                  void *context, uint32_t *destination);
    int32_t (*dispose)(uint32_t endpoint);
    int32_t (*received)(uint32_t source, const void *packets);
    const void *(*string_create)(const void *allocator, const char *text, uint32_t encoding);
    uint32_t client;
    uint32_t source;
    uint32_t destination;
    tb_platform_atomic_u32 heard; /* The first three bytes that came, and 1 before them. */
} other_program;

static void hear(const void *packets, void *context, void *connection)
{
    other_program *const program = (other_program *)context;
    const uint8_t *const data = (const uint8_t *)packets + 14;
    (void)connection;
    tb_platform_atomic_u32_store(&program->heard, (1u << 24) | ((uint32_t)data[0] << 16) |
                                                      ((uint32_t)data[1] << 8) | data[2]);
}

/* False where the system's MIDI server does not run, as in some virtual machines. */
static bool begin_program(other_program *program)
{
    const tb_library_binding midi[] = {
        {"MIDIClientCreate", (tb_library_function *)&program->client_create, true},
        {"MIDIClientDispose", (tb_library_function *)&program->client_dispose, true},
        {"MIDISourceCreate", (tb_library_function *)&program->source_create, true},
        {"MIDIDestinationCreate", (tb_library_function *)&program->destination_create, true},
        {"MIDIEndpointDispose", (tb_library_function *)&program->dispose, true},
        {"MIDIReceived", (tb_library_function *)&program->received, true},
    };
    const tb_library_binding foundation[] = {
        {"CFStringCreateWithCString", (tb_library_function *)&program->string_create, true},
    };
    TB_TEST_REQUIRE(tb_library_open("CoreMIDI.framework/CoreMIDI", TB_LIBRARY_SEARCH_SYSTEM,
                                    &program->midi, NULL) == TB_LIBRARY_OK);
    TB_TEST_REQUIRE(tb_library_open("CoreFoundation.framework/CoreFoundation",
                                    TB_LIBRARY_SEARCH_SYSTEM, &program->foundation,
                                    NULL) == TB_LIBRARY_OK);
    TB_TEST_REQUIRE(tb_library_bind(program->midi, midi, TB_TEST_COUNT_OF(midi), NULL) ==
                    TB_LIBRARY_OK);
    TB_TEST_REQUIRE(tb_library_bind(program->foundation, foundation, TB_TEST_COUNT_OF(foundation),
                                    NULL) == TB_LIBRARY_OK);
    /* The names live as long as the process, which ends with this case. */
    return program->client_create(program->string_create(NULL, "badger test", UTF8), NULL, NULL,
                                  &program->client) == 0 &&
           program->source_create(program->client, program->string_create(NULL, SOURCE_NAME, UTF8),
                                  &program->source) == 0 &&
           program->destination_create(program->client,
                                       program->string_create(NULL, DESTINATION_NAME, UTF8), hear,
                                       program, &program->destination) == 0;
}

/* The id of a port by its name, waiting up to two seconds for Core MIDI to tell of it. */
static bool id_of(tb_midi_system *midi, tb_midi_direction direction, const char *name, char *id)
{
    for (size_t turn = 0; turn < 200; turn++)
    {
        tb_midi_port_info ports[32] = TB_ZERO;
        const size_t count = tb_midi_system_list(midi, direction, ports, 32);
        for (size_t index = 0; index < count && index < 32; index++)
        {
            if (tb_str_equal(ports[index].name, name))
            {
                memcpy(id, ports[index].id, TB_MIDI_NAME_SIZE);
                return true;
            }
        }
        tb_platform_sleep(10000000);
    }
    return false;
}

TB_TEST(midi_macos, a_port_of_another_program_is_heard_and_played)
{
    /* One packet of three bytes, now: how many packets, its time, its length and its data. */
    static const uint8_t packets[20] = {1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 0, 0x93, 60, 101};
    other_program program = TB_ZERO;
    tb_midi_system *midi = NULL;
    tb_midi_input *input = NULL;
    tb_midi_output *output = NULL;
    tb_midi_error error = TB_ZERO;
    tb_midi_message message = TB_ZERO;
    char source[TB_MIDI_NAME_SIZE] = {0};
    char destination[TB_MIDI_NAME_SIZE] = {0};
    if (!begin_program(&program) || tb_midi_system_open(NULL, &midi, &error) != TB_MIDI_OK)
    {
        TB_TEST_SKIP("Core MIDI's server does not run here");
    }
    TB_TEST_REQUIRE(id_of(midi, TB_MIDI_INPUT, SOURCE_NAME, source));
    TB_TEST_REQUIRE(id_of(midi, TB_MIDI_OUTPUT, DESTINATION_NAME, destination));
    TB_TEST_REQUIRE(tb_midi_input_open(midi, source, &input, &error) == TB_MIDI_OK);
    TB_TEST_REQUIRE(tb_midi_output_open(midi, destination, &output, &error) == TB_MIDI_OK);

    uint32_t words[5] = {0};
    memcpy(words, packets, sizeof(packets));
    TB_TEST_REQUIRE_INT(program.received(program.source, words), ==, 0);
    bool is_taken = false;
    for (size_t turn = 0; turn < 2000 && !is_taken; turn++)
    {
        is_taken = tb_midi_input_take(input, &message);
        tb_platform_sleep(1000000);
    }
    TB_TEST_REQUIRE(is_taken);
    TB_TEST_EXPECT_INT(message.kind, ==, TB_MIDI_NOTE_ON);
    TB_TEST_EXPECT_UINT(message.channel, ==, 3);
    TB_TEST_EXPECT_UINT(message.value, ==, 101);

    const tb_midi_message sent = tb_midi_control(2, 74, 33);
    TB_TEST_EXPECT_INT(tb_midi_output_send(output, &sent), ==, TB_MIDI_OK);
    for (size_t turn = 0; turn < 2000 && tb_platform_atomic_u32_load(&program.heard) == 0; turn++)
    {
        tb_platform_sleep(1000000);
    }
    TB_TEST_EXPECT_UINT(tb_platform_atomic_u32_load(&program.heard), ==, 0x01B24A21u);

    TB_TEST_EXPECT(tb_midi_input_check(input) && tb_midi_output_check(output));
    TB_TEST_EXPECT_INT(program.dispose(program.source), ==, 0);
    bool is_there = true;
    for (size_t turn = 0; turn < 200 && is_there; turn++)
    {
        is_there = tb_midi_input_check(input);
        tb_platform_sleep(10000000);
    }
    TB_TEST_EXPECT(!is_there);
    tb_midi_input_close(input);
    tb_midi_output_close(output);
    tb_midi_system_close(midi);
    (void)program.client_dispose(program.client);
}
