/* What MIDI's ports share with the backends of platforms. */
#ifndef TB_MIDI_PRIVATE_PORT_H
#define TB_MIDI_PRIVATE_PORT_H

#include "badger/midi_port.h"

/* Say why a call failed, as tb_fmt_buffer() formats. `error` may be NULL. Returns `result`. */
tb_midi_result tb_midi_fail(tb_midi_error *error, tb_midi_result result, const char *format, ...);

/* Put a port in a list that a backend makes, where there is room. Its id is `id`, or where that is
 * NULL its name, with its order among those of the same name from the second on. `*count` is how
 * many there are; a backend begins with 0. */
void tb_midi_list_port(tb_midi_port_info *ports, size_t room, size_t *count, const char *name,
                       size_t same_before, const char *id);

/* What a system was made of. */
const tb_midi_backend *tb_midi_system_backend(const tb_midi_system *system);
void *tb_midi_system_native(tb_midi_system *system);

#endif
