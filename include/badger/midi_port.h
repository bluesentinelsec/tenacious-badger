/** @file midi_port.h
 * @brief MIDI ports: the keyboards, controllers and synthesizers that are plugged in, and virtual
 * ones that a program makes for itself.
 *
 * @code
 * tb_midi_system *midi = NULL;
 * tb_midi_input *keyboard = NULL;
 * if (tb_midi_system_open(NULL, &midi, NULL) == TB_MIDI_OK &&
 *     tb_midi_input_open(midi, NULL, &keyboard, NULL) == TB_MIDI_OK)
 * {
 *     // on the thread that plays:
 *     tb_midi_message message = TB_ZERO;
 *     while (tb_midi_input_take(keyboard, &message))
 *     {
 *     }
 * }
 * @endcode
 *
 * **A device that goes** leaves its input open. tb_midi_input_check(), called about once a second,
 * notices that it is gone and opens it again when it is back. As it goes, the input gives a
 * #TB_MIDI_RESET, so that a tb_midi_map lets go of the keys that were held.
 *
 * **Virtual ports** are those of a system made with tb_midi_system_create_virtual(). The program
 * makes them, plays what comes of their inputs and hears what goes to their outputs. They need no
 * device and no system, and are the same everywhere.
 *
 * **Another system** of ports is a tb_midi_backend, given to tb_midi_system_create().
 *
 * @par Threading
 * Stage-owned: one thread opens, checks and closes. An input may be taken from by one other thread,
 * which neither waits nor allocates in doing so, and an output may be sent to by one other. Neither
 * may be closed while the other thread uses it.
 */
#ifndef TB_MIDI_PORT_H
#define TB_MIDI_PORT_H

#include "badger/allocator.h"
#include "badger/api.h"
#include "badger/midi.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief How a call about ports ended. */
typedef enum tb_midi_result
{
    TB_MIDI_OK,          /**< It was done. */
    TB_MIDI_INVALID,     /**< An argument cannot be used. */
    TB_MIDI_UNAVAILABLE, /**< This computer has no MIDI, or its library is missing. */
    TB_MIDI_NOT_FOUND,   /**< There is no such port. */
    TB_MIDI_BUSY,        /**< Another program has the port. */
    TB_MIDI_GONE,        /**< The port's device is not there any more. */
    TB_MIDI_FAILED       /**< The system refused, for a reason of its own. */
} tb_midi_result;

/** @brief Which way a port goes. */
typedef enum tb_midi_direction
{
    TB_MIDI_INPUT, /**< Messages come of it: a keyboard. */
    TB_MIDI_OUTPUT /**< Messages go to it: a synthesizer. */
} tb_midi_direction;

/** @brief The bytes of a port's id and of its name, their NUL included. */
#define TB_MIDI_NAME_SIZE 256

/** @brief A port that there is. */
typedef struct tb_midi_port_info
{
    /** What opens it, and is the same when it is plugged in again. Two devices of one name are
     * told apart by their order. */
    char id[TB_MIDI_NAME_SIZE];
    char name[TB_MIDI_NAME_SIZE]; /**< For people. */
} tb_midi_port_info;

/** @brief Why a call failed, in words. */
typedef struct tb_midi_error
{
    char message[TB_MIDI_NAME_SIZE]; /**< Empty when nothing did. */
} tb_midi_error;

/** @brief Takes bytes that came, from whichever thread they came on. It never waits.
 * @param receiver As it was given to tb_midi_backend::open_port. @param bytes They, until it
 * returns.
 * @param length How many. @param time When they came, by tb_platform_clock_nanoseconds(). */
typedef void tb_midi_receive(void *receiver, const uint8_t *bytes, size_t length, uint64_t time);

/** @brief A system of ports. Each function is required, and is called on the thread that the
 * system belongs to, but for `send`. */
typedef struct tb_midi_backend
{
    /** Release it; its ports are closed. */
    void (*close_system)(void *native);
    /** Write up to `room` ports, and return how many there are. */
    size_t (*list)(void *native, tb_midi_direction direction, tb_midi_port_info *ports,
                   size_t room);
    /** Open a port, and for an input call `receive` with all that comes. On failure nothing is
     * left open, and `error` says why. */
    tb_midi_result (*open_port)(void *native, tb_midi_direction direction, const char *id,
                                tb_midi_receive *receive, void *receiver, void **port,
                                tb_midi_error *error);
    /** Close a port. After it, `receive` is not called. */
    void (*close_port)(void *native, void *port);
    /** Whether a port that was opened is still that of a device that is there. */
    bool (*is_alive)(void *native, void *port);
    /** Send a whole message to an output. */
    tb_midi_result (*send)(void *native, void *port, const uint8_t *bytes, size_t length);
} tb_midi_backend;

/** @brief A system of ports. */
typedef struct tb_midi_system tb_midi_system;
/** @brief A port that messages come of. */
typedef struct tb_midi_input tb_midi_input;
/** @brief A port that messages go to. */
typedef struct tb_midi_output tb_midi_output;

/** @brief Open the ports of this computer. @param allocator Where memory comes from, copied; NULL
 * is the engine's heap. @param[out] system Required: the caller's, for tb_midi_system_close(); NULL
 * on failure. @param[out] error Why not; NULL for no matter.
 * @return OK; or UNAVAILABLE. It is OK where no device is plugged in.
 *
 * Windows starts its MIDI service when a program first asks for ports, here or in
 * tb_midi_system_list(), which may take seconds: ask as a program starts, and not within a frame.
 */
TB_API tb_midi_result tb_midi_system_open(const tb_allocator *allocator, tb_midi_system **system,
                                          tb_midi_error *error);

/** @brief Make a system of a backend. @param backend Required, and copied. @param native What its
 * functions are given; the backend's `close` releases it. @param allocator As
 * tb_midi_system_open().
 * @return The caller's, never NULL; release it with tb_midi_system_close(). */
TB_API tb_midi_system *tb_midi_system_create(const tb_midi_backend *backend, void *native,
                                             const tb_allocator *allocator);

/** @brief Close a system. @param system It, whose inputs and outputs are closed; or NULL. */
TB_API void tb_midi_system_close(tb_midi_system *system);

/** @brief Say which ports there are. @param system Required. @param direction Which of them.
 * @param[out] ports Room for `room` of them; NULL with 0. @param room How many fit.
 * @return How many there are, which may be more. */
TB_API size_t tb_midi_system_list(tb_midi_system *system, tb_midi_direction direction,
                                  tb_midi_port_info *ports, size_t room);

/** @brief Open an input. @param system Required; it outlives the input. @param id Of which port, or
 * NULL for the first. @param[out] input Required: the caller's, for tb_midi_input_close(); NULL on
 * failure. @param[out] error Why not; NULL for no matter.
 * @return OK; NOT_FOUND; BUSY; or FAILED. */
TB_API tb_midi_result tb_midi_input_open(tb_midi_system *system, const char *id,
                                         tb_midi_input **input, tb_midi_error *error);

/** @brief Close an input. @param input It, or NULL. */
TB_API void tb_midi_input_close(tb_midi_input *input);

/** @brief Take the next message that came. @param input Required. @param[out] message Required. Its
 * time is when it came, by tb_platform_clock_nanoseconds(). A maker's own borrows its bytes from
 * the input, until the next is taken.
 * @return Whether there was one. */
TB_API bool tb_midi_input_take(tb_midi_input *input, tb_midi_message *message);

/** @brief See whether an input's device is there, and open it again if it has come back. It asks
 * the system, so it is for about once a second and not for the thread that plays.
 * @param input Required. @return Whether it is there. */
TB_API bool tb_midi_input_check(tb_midi_input *input);

/** @brief How many bytes were lost, since nothing took them in time. @param input Required.
 * @return How many, ever. */
TB_API size_t tb_midi_input_lost(const tb_midi_input *input);

/** @brief Open an output. @param system Required; it outlives the output. @param id Of which port,
 * or NULL for the first. @param[out] output Required: the caller's, for tb_midi_output_close();
 * NULL on failure. @param[out] error Why not; NULL for no matter.
 * @return OK; NOT_FOUND; BUSY; or FAILED. */
TB_API tb_midi_result tb_midi_output_open(tb_midi_system *system, const char *id,
                                          tb_midi_output **output, tb_midi_error *error);

/** @brief Close an output. @param output It, or NULL. */
TB_API void tb_midi_output_close(tb_midi_output *output);

/** @brief Send a message, now. @param output Required. @param message Required. A maker's own has
 * at most #TB_MIDI_MOST_EXCLUSIVE bytes.
 * @return OK; INVALID for a maker's own that is longer; GONE when the device is not there; or
 * FAILED. */
TB_API tb_midi_result tb_midi_output_send(tb_midi_output *output, const tb_midi_message *message);

/** @brief See whether an output's device is there, and open it again if it has come back; as
 * tb_midi_input_check(). No other thread may be sending.
 * @param output Required. @return Whether it is there. */
TB_API bool tb_midi_output_check(tb_midi_output *output);

/** @brief Make a system of virtual ports, which has none at first. @param allocator As
 * tb_midi_system_open(). @return The caller's, never NULL; release it with
 * tb_midi_system_close(). */
TB_API tb_midi_system *tb_midi_system_create_virtual(const tb_allocator *allocator);

/** @brief Plug in a virtual port. @param system Required: a virtual one. @param direction Which
 * way.
 * @param name Required: its name, and its id; cut to #TB_MIDI_NAME_SIZE.
 * @return Whether it is there now: false when a port of that direction has the name already. */
TB_API bool tb_midi_virtual_add(tb_midi_system *system, tb_midi_direction direction,
                                const char *name);

/** @brief Unplug a virtual port. @param system Required: a virtual one. @param direction Which way.
 * @param name Required. @return Whether there was one. */
TB_API bool tb_midi_virtual_remove(tb_midi_system *system, tb_midi_direction direction,
                                   const char *name);

/** @brief Play a virtual input, as its device would. @param system Required: a virtual one.
 * @param name Required: which. @param message Required. Its time is when it comes, in nanoseconds;
 * a test may give any.
 * @return Whether an input is open to hear it.
 * @par Threading Externally synchronized: one thread at a time plays and plugs virtual ports. */
TB_API bool tb_midi_virtual_play(tb_midi_system *system, const char *name,
                                 const tb_midi_message *message);

/** @brief Hear what was sent to a virtual output: the oldest message that was not heard yet.
 * @param system Required: a virtual one. @param name Required: which. @param[out] message Required.
 * Its time is when it was sent. A maker's own borrows its bytes from the system, until the next is
 * heard. @return Whether there was one.
 * @par Threading Externally synchronized with whoever sends to the output. */
TB_API bool tb_midi_virtual_hear(tb_midi_system *system, const char *name,
                                 tb_midi_message *message);

/** @brief What a result is called. @param result Any. @return Static, never NULL. */
TB_API const char *tb_midi_result_name(tb_midi_result result);

#endif
