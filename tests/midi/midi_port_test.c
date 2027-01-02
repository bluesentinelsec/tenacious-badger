/* MIDI ports: virtual ones on every platform, and those of this computer where it has any. */
#include "badger/midi_port.h"

#include "badger/test.h"

#include "badger/language.h"
#include "badger/platform.h"
#include "badger/str.h"
#include "badger/thread.h"

#include "../support/counting_allocator.h"

#include <string.h>

static tb_midi_message at_time(tb_midi_message message, uint64_t time)
{
    message.time = time;
    return message;
}

TB_TEST(midi_port, a_virtual_keyboard_is_played_and_heard)
{
    static const uint8_t own[] = {0x7D, 1, 2, 3, 4, 5, 6, 7, 8, 9};
    tb_midi_system *const midi = tb_midi_system_create_virtual(NULL);
    tb_midi_port_info ports[4] = TB_ZERO;
    tb_midi_input *input = NULL;
    tb_midi_error error = TB_ZERO;
    tb_midi_message message = TB_ZERO;
    TB_TEST_EXPECT_INT(tb_midi_input_open(midi, NULL, &input, &error), ==, TB_MIDI_NOT_FOUND);
    TB_TEST_EXPECT(input == NULL && error.message[0] != '\0');
    TB_TEST_EXPECT(tb_midi_virtual_add(midi, TB_MIDI_INPUT, "Keys"));
    TB_TEST_EXPECT(!tb_midi_virtual_add(midi, TB_MIDI_INPUT, "Keys"));
    TB_TEST_EXPECT(tb_midi_virtual_add(midi, TB_MIDI_INPUT, "Pads"));
    TB_TEST_EXPECT(tb_midi_virtual_add(midi, TB_MIDI_OUTPUT, "Keys"));
    TB_TEST_REQUIRE(tb_midi_system_list(midi, TB_MIDI_INPUT, ports, 4) == 2);
    TB_TEST_EXPECT_STRING(ports[0].id, ==, "Keys");
    TB_TEST_EXPECT_STRING(ports[1].name, ==, "Pads");
    TB_TEST_EXPECT_UINT(tb_midi_system_list(midi, TB_MIDI_INPUT, ports, 1), ==, 2);
    TB_TEST_EXPECT_UINT(tb_midi_system_list(midi, TB_MIDI_OUTPUT, NULL, 0), ==, 1);

    const tb_midi_message played = at_time(tb_midi_note_on(3, 60, 99), 12345);
    TB_TEST_EXPECT(!tb_midi_virtual_play(midi, "Keys", &played));
    TB_TEST_REQUIRE(tb_midi_input_open(midi, NULL, &input, &error) == TB_MIDI_OK);
    TB_TEST_EXPECT_STRING(error.message, ==, "");
    TB_TEST_EXPECT(!tb_midi_input_take(input, &message));
    TB_TEST_EXPECT(tb_midi_virtual_play(midi, "Keys", &played));
    const tb_midi_message makers = {
        .kind = TB_MIDI_SYSTEM_EXCLUSIVE, .time = 12350, .bytes = own, .length = sizeof(own)};
    TB_TEST_EXPECT(tb_midi_virtual_play(midi, "Keys", &makers));
    TB_TEST_REQUIRE(tb_midi_input_take(input, &message));
    TB_TEST_EXPECT_INT(message.kind, ==, TB_MIDI_NOTE_ON);
    TB_TEST_EXPECT_UINT(message.channel, ==, 3);
    TB_TEST_EXPECT_UINT(message.time, ==, 12345);
    TB_TEST_REQUIRE(tb_midi_input_take(input, &message));
    TB_TEST_EXPECT_UINT(message.time, ==, 12350);
    TB_TEST_REQUIRE(message.length == sizeof(own));
    TB_TEST_EXPECT_BYTES(message.bytes, own, sizeof(own));
    TB_TEST_EXPECT(!tb_midi_input_take(input, &message));
    tb_midi_input_close(input);
    tb_midi_input_close(NULL);
    tb_midi_system_close(midi);
    tb_midi_system_close(NULL);
}

TB_TEST(midi_port, a_virtual_output_keeps_what_is_sent)
{
    static const uint8_t own[TB_MIDI_MOST_EXCLUSIVE + 1] = {0};
    tb_midi_system *const midi = tb_midi_system_create_virtual(NULL);
    tb_midi_output *output = NULL;
    tb_midi_output *other = NULL;
    tb_midi_message message = TB_ZERO;
    (void)tb_midi_virtual_add(midi, TB_MIDI_OUTPUT, "Synth");
    TB_TEST_EXPECT_INT(tb_midi_output_open(midi, "Other", &output, NULL), ==, TB_MIDI_NOT_FOUND);
    TB_TEST_REQUIRE(tb_midi_output_open(midi, "Synth", &output, NULL) == TB_MIDI_OK);
    TB_TEST_EXPECT_INT(tb_midi_output_open(midi, "Synth", &other, NULL), ==, TB_MIDI_BUSY);
    TB_TEST_EXPECT_POINTER(other, ==, NULL);
    for (uint8_t index = 0; index < 100; index++)
    {
        const tb_midi_message sent = tb_midi_control(1, 7, index);
        TB_TEST_EXPECT_INT(tb_midi_output_send(output, &sent), ==, TB_MIDI_OK);
    }
    tb_midi_message makers = {
        .kind = TB_MIDI_SYSTEM_EXCLUSIVE, .bytes = own, .length = TB_MIDI_MOST_EXCLUSIVE};
    TB_TEST_EXPECT_INT(tb_midi_output_send(output, &makers), ==, TB_MIDI_OK);
    makers.length++;
    TB_TEST_EXPECT_INT(tb_midi_output_send(output, &makers), ==, TB_MIDI_INVALID);
    for (uint8_t index = 0; index < 100; index++)
    {
        TB_TEST_REQUIRE(tb_midi_virtual_hear(midi, "Synth", &message));
        TB_TEST_EXPECT_UINT(message.value, ==, index);
        TB_TEST_EXPECT(message.time > 0);
    }
    TB_TEST_REQUIRE(tb_midi_virtual_hear(midi, "Synth", &message));
    TB_TEST_EXPECT_UINT(message.length, ==, TB_MIDI_MOST_EXCLUSIVE);
    TB_TEST_EXPECT(!tb_midi_virtual_hear(midi, "Synth", &message));
    TB_TEST_EXPECT(!tb_midi_virtual_hear(midi, "Other", &message));
    tb_midi_output_close(output);
    tb_midi_output_close(NULL);
    tb_midi_system_close(midi);
}

TB_TEST(midi_port, a_device_that_goes_is_opened_again_when_it_is_back)
{
    tb_counting_allocator counting = TB_ZERO;
    const tb_allocator allocator = tb_counting_allocator_start(&counting);
    tb_midi_system *const midi = tb_midi_system_create_virtual(&allocator);
    tb_midi_input *input = NULL;
    tb_midi_output *output = NULL;
    tb_midi_message message = TB_ZERO;
    const tb_midi_message played = tb_midi_note_on(0, 60, 99);
    (void)tb_midi_virtual_add(midi, TB_MIDI_INPUT, "Keys");
    (void)tb_midi_virtual_add(midi, TB_MIDI_OUTPUT, "Synth");
    TB_TEST_REQUIRE(tb_midi_input_open(midi, "Keys", &input, NULL) == TB_MIDI_OK);
    TB_TEST_REQUIRE(tb_midi_output_open(midi, "Synth", &output, NULL) == TB_MIDI_OK);
    TB_TEST_EXPECT(tb_midi_input_check(input) && tb_midi_output_check(output));
    (void)tb_midi_virtual_play(midi, "Keys", &played);
    TB_TEST_EXPECT(tb_midi_virtual_remove(midi, TB_MIDI_INPUT, "Keys"));
    TB_TEST_EXPECT(!tb_midi_virtual_remove(midi, TB_MIDI_INPUT, "Keys"));
    TB_TEST_EXPECT(tb_midi_virtual_remove(midi, TB_MIDI_OUTPUT, "Synth"));
    TB_TEST_EXPECT_INT(tb_midi_output_send(output, &played), ==, TB_MIDI_GONE);
    TB_TEST_EXPECT(!tb_midi_input_check(input) && !tb_midi_output_check(output));
    TB_TEST_EXPECT(!tb_midi_input_check(input));
    TB_TEST_EXPECT_INT(tb_midi_output_send(output, &played), ==, TB_MIDI_GONE);
    /* What was played before it went, and then the end of it, once. */
    TB_TEST_REQUIRE(tb_midi_input_take(input, &message));
    TB_TEST_EXPECT_INT(message.kind, ==, TB_MIDI_NOTE_ON);
    TB_TEST_REQUIRE(tb_midi_input_take(input, &message));
    TB_TEST_EXPECT_INT(message.kind, ==, TB_MIDI_RESET);
    TB_TEST_EXPECT(!tb_midi_input_take(input, &message));
    (void)tb_midi_virtual_add(midi, TB_MIDI_INPUT, "Keys");
    (void)tb_midi_virtual_add(midi, TB_MIDI_OUTPUT, "Synth");
    TB_TEST_EXPECT(tb_midi_input_check(input) && tb_midi_output_check(output));
    (void)tb_midi_virtual_play(midi, "Keys", &played);
    TB_TEST_REQUIRE(tb_midi_input_take(input, &message));
    TB_TEST_EXPECT_INT(message.kind, ==, TB_MIDI_NOTE_ON);
    TB_TEST_EXPECT_INT(tb_midi_output_send(output, &played), ==, TB_MIDI_OK);
    /* Unplugged and plugged in between two looks, it is another port, and is followed too. */
    (void)tb_midi_virtual_remove(midi, TB_MIDI_INPUT, "Keys");
    (void)tb_midi_virtual_add(midi, TB_MIDI_INPUT, "Keys");
    TB_TEST_EXPECT(tb_midi_input_check(input));
    TB_TEST_REQUIRE(tb_midi_input_take(input, &message));
    TB_TEST_EXPECT_INT(message.kind, ==, TB_MIDI_RESET);
    TB_TEST_EXPECT(tb_midi_virtual_play(midi, "Keys", &played));
    tb_midi_input_close(input);
    tb_midi_output_close(output);
    tb_midi_system_close(midi);
    TB_TEST_EXPECT_STRING(tb_counting_allocator_violation(&counting), ==, "none");
}

TB_TEST(midi_port, what_is_not_taken_in_time_is_lost_whole)
{
    tb_midi_system *const midi = tb_midi_system_create_virtual(NULL);
    tb_midi_input *input = NULL;
    tb_midi_message message = TB_ZERO;
    size_t taken = 0;
    (void)tb_midi_virtual_add(midi, TB_MIDI_INPUT, "Keys");
    TB_TEST_REQUIRE(tb_midi_input_open(midi, "Keys", &input, NULL) == TB_MIDI_OK);
    for (size_t index = 0; index < 5000; index++)
    {
        const tb_midi_message played = tb_midi_control(0, 1, (uint8_t)(index % 128));
        (void)tb_midi_virtual_play(midi, "Keys", &played);
    }
    const size_t lost = tb_midi_input_lost(input);
    while (tb_midi_input_take(input, &message))
    {
        TB_TEST_EXPECT_UINT(message.value, ==, taken % 128);
        taken++;
    }
    TB_TEST_EXPECT(lost > 0);
    TB_TEST_EXPECT_UINT(taken + lost / 3, ==, 5000);
    tb_midi_input_close(input);
    tb_midi_system_close(midi);
}

#define THREAD_MESSAGES 50000u

static void play_from_thread(void *argument)
{
    tb_midi_system *const midi = (tb_midi_system *)argument;
    for (uint32_t index = 0; index < THREAD_MESSAGES; index++)
    {
        const tb_midi_message played = at_time(tb_midi_bend(0, (uint16_t)(index % 16384)), index);
        (void)tb_midi_virtual_play(midi, "Keys", &played);
        if (index % 1000 == 999)
        {
            tb_platform_sleep(1000000);
        }
    }
}

TB_TEST(midi_port, one_thread_plays_while_another_takes)
{
    tb_midi_system *const midi = tb_midi_system_create_virtual(NULL);
    tb_midi_input *input = NULL;
    tb_midi_message message = TB_ZERO;
    tb_thread thread = TB_ZERO;
    uint32_t taken = 0;
    uint64_t last = 0;
    (void)tb_midi_virtual_add(midi, TB_MIDI_INPUT, "Keys");
    TB_TEST_REQUIRE(tb_midi_input_open(midi, "Keys", &input, NULL) == TB_MIDI_OK);
    tb_thread_create(&thread, play_from_thread, midi);
    while (taken + tb_midi_input_lost(input) / 3 < THREAD_MESSAGES)
    {
        if (tb_midi_input_take(input, &message))
        {
            TB_TEST_EXPECT(message.value == message.time % 16384 &&
                           (taken == 0 || message.time > last));
            last = message.time;
            taken++;
        }
    }
    tb_thread_join(&thread);
    TB_TEST_EXPECT(taken > 0);
    tb_midi_input_close(input);
    tb_midi_system_close(midi);
}

/* A port that is heard by an input of the same name, as Linux has for programs to meet at. */
static bool find_loop(tb_midi_system *midi, char *id)
{
    tb_midi_port_info inputs[32] = TB_ZERO;
    tb_midi_port_info outputs[32] = TB_ZERO;
    const size_t input_count = tb_midi_system_list(midi, TB_MIDI_INPUT, inputs, 32);
    const size_t output_count = tb_midi_system_list(midi, TB_MIDI_OUTPUT, outputs, 32);
    for (size_t input = 0; input < input_count && input < 32; input++)
    {
        for (size_t output = 0; output < output_count && output < 32; output++)
        {
            if (tb_str_equal(inputs[input].id, outputs[output].id) &&
                tb_str_find(inputs[input].name, 0, TB_STR_END, "Midi Through") != TB_STR_NOT_FOUND)
            {
                memcpy(id, inputs[input].id, TB_MIDI_NAME_SIZE);
                return true;
            }
        }
    }
    return false;
}

/* Take a message within a second. */
static bool take_soon(tb_midi_input *input, tb_midi_message *message)
{
    for (size_t turn = 0; turn < 1000; turn++)
    {
        if (tb_midi_input_take(input, message))
        {
            return true;
        }
        tb_platform_sleep(1000000);
    }
    return false;
}

/* The ports of this computer, whatever it has. Nothing that sounds is sent to them: only to a port
 * that is for programs to hear one another. */
TB_TEST(midi_port, the_ports_of_this_computer_are_listed_and_opened)
{
    static const uint8_t own[] = {0x7D, 1, 2, 3, 4, 5, 6, 7, 8, 9};
    tb_midi_system *midi = NULL;
    tb_midi_error error = TB_ZERO;
    tb_midi_input *input = NULL;
    tb_midi_output *output = NULL;
    tb_midi_message message = TB_ZERO;
    char id[TB_MIDI_NAME_SIZE] = {0};
    const tb_midi_result result = tb_midi_system_open(NULL, &midi, &error);
    TB_TEST_EXPECT((result == TB_MIDI_OK) == (midi != NULL));
    if (result != TB_MIDI_OK)
    {
        TB_TEST_EXPECT_INT(result, ==, TB_MIDI_UNAVAILABLE);
        TB_TEST_EXPECT(error.message[0] != '\0');
        TB_TEST_SKIP("this computer has no MIDI");
    }
    TB_TEST_EXPECT_INT(tb_midi_input_open(midi, "no such device", &input, &error), ==,
                       TB_MIDI_NOT_FOUND);
    if (find_loop(midi, id))
    {
        TB_TEST_REQUIRE(tb_midi_input_open(midi, id, &input, &error) == TB_MIDI_OK);
        TB_TEST_REQUIRE(tb_midi_output_open(midi, id, &output, &error) == TB_MIDI_OK);
        const uint64_t before = tb_platform_clock_nanoseconds();
        const tb_midi_message bend = tb_midi_bend(4, 12345);
        const tb_midi_message makers = {
            .kind = TB_MIDI_SYSTEM_EXCLUSIVE, .bytes = own, .length = sizeof(own)};
        TB_TEST_EXPECT_INT(tb_midi_output_send(output, &bend), ==, TB_MIDI_OK);
        TB_TEST_EXPECT_INT(tb_midi_output_send(output, &makers), ==, TB_MIDI_OK);
        TB_TEST_REQUIRE(take_soon(input, &message));
        TB_TEST_EXPECT_UINT(message.value, ==, 12345);
        TB_TEST_EXPECT_UINT(message.channel, ==, 4);
        TB_TEST_EXPECT(message.time >= before);
        TB_TEST_REQUIRE(take_soon(input, &message));
        TB_TEST_REQUIRE(message.length == sizeof(own));
        TB_TEST_EXPECT_BYTES(message.bytes, own, sizeof(own));
        TB_TEST_EXPECT(tb_midi_input_check(input) && tb_midi_output_check(output));
    }
    else if (tb_midi_system_list(midi, TB_MIDI_OUTPUT, NULL, 0) > 0)
    {
        /* Letting go of a key that is not held is heard by no one. */
        const tb_midi_message off = tb_midi_note_off(15, 0);
        const tb_midi_result opened = tb_midi_output_open(midi, NULL, &output, &error);
        TB_TEST_CONTEXT("%s", error.message);
        TB_TEST_EXPECT(opened == TB_MIDI_OK || opened == TB_MIDI_BUSY || opened == TB_MIDI_FAILED);
        if (output != NULL)
        {
            TB_TEST_EXPECT_INT(tb_midi_output_send(output, &off), ==, TB_MIDI_OK);
            TB_TEST_EXPECT(tb_midi_output_check(output));
        }
    }
    tb_midi_input_close(input);
    tb_midi_output_close(output);
    tb_midi_system_close(midi);
}
