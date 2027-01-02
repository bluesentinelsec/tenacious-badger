#include "badger/midi_port.h"

#include "not_implemented.h"

/* Standard C knows no devices. Virtual ports, which need none, work everywhere. */

tb_midi_result tb_midi_system_open(const tb_allocator *allocator, tb_midi_system **system,
                                   tb_midi_error *error)
{
    (void)allocator;
    (void)system;
    (void)error;
    tb_default_not_implemented("platform.midi", "tb_midi_system_open");
}
