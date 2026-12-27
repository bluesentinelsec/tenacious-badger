/* NVIDIA Streamline as the program's one use of it: loaded, checked and
 * started for a device by whichever feature first wants it, shared by those
 * that follow, and stopped by the last to let go. */
#ifndef TB_STREAMLINE_SESSION_H
#define TB_STREAMLINE_SESSION_H

#include "streamline_abi.h"

#include "badger/rhi.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct tb_log;

/* sl.interposer.dll's functions, which a feature calls with a frame. */
typedef struct tb_streamline_functions
{
    tb_sl_set_constants_function *set_constants;
    tb_sl_set_tags_function *set_tags;
    tb_sl_evaluate_function *evaluate;
    tb_sl_free_function *free_resources;
} tb_streamline_functions;

typedef struct tb_streamline tb_streamline;

/* Whether a device could have it, found without loading anything: `why`, of
 * `capacity` bytes, receives why not. */
bool tb_streamline_available(tb_rhi_device *device, char *why, size_t capacity);

/* Start it for a device, or share the one started: NULL, with `why`, where it
 * does not start or serves another device. Each is let go once, with the GPU
 * idle and before the device goes. `log` is borrowed until the last is. */
tb_streamline *tb_streamline_acquire(tb_rhi_device *device, struct tb_log *log, char *why,
                                     size_t capacity);
void tb_streamline_release(tb_streamline *session);

const tb_streamline_functions *tb_streamline_functions_of(const tb_streamline *session);

/* Whether the device runs a feature: a result of Streamline's. */
int tb_streamline_supports(tb_streamline *session, uint32_t feature);

/* A feature's own function by its name: a result of Streamline's. */
int tb_streamline_find(tb_streamline *session, uint32_t feature, const char *name, void **function);

/* Load what shows generated frames, or unload it, with the GPU idle and no swap
 * chain: a result of Streamline's. While it is loaded each swap chain made is
 * one of its own, which costs a copy of every frame, so it is loaded only while
 * a generator runs. */
int tb_streamline_load_generation(tb_streamline *session, bool loaded);

/* Whether Reflex paces the device's frames, as what shows generated ones
 * needs: Reflex says so, and it asks. */
void tb_streamline_set_paced(tb_streamline *session, bool paced);
bool tb_streamline_paced(const tb_streamline *session);

/* What names a frame to every feature, by the renderer's number for it: a
 * result of Streamline's. The token is Streamline's, good for that frame. */
int tb_streamline_token(tb_streamline *session, uint64_t frame, void **token);

/* Write what a result means to a player, and `what` was called; false. */
bool tb_streamline_fail(char *why, size_t capacity, const char *what, int result);

#endif
