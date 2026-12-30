/* The settings a host's program starts with, in their layers: the engine's
 * and the host's, the host's defaults, the player's file, and what the
 * command line gives. The studio's main and a game's both begin with them.
 *
 * Threading: stage-owned, on the thread that starts the program. */
#ifndef TB_HOST_LAYERS_H
#define TB_HOST_LAYERS_H

#include "badger/host.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* What the layers are made from. Each pointer is borrowed for the call. */
typedef struct tb_host_layers
{
    const char *program; /* Required: its name, for its messages and its file's directory. */
    bool developer;      /* With the engine's developer settings. */
    /* Settings read in place of the player's file, which is then neither
     * read nor saved; NULL for the player's. */
    const char *in_place_of_player;
    const char *settings_file; /* The player's file; NULL for the usual one. */
    const char *const *values; /* Each NAME=VALUE of the command line; NULL at count zero. */
    size_t value_count;
    const char *renderer; /* graphics.renderer; NULL when it was not given. */
    int64_t frames;       /* developer.frame_count; 0 when it was not given. */
} tb_host_layers;

/* Add the engine's and the host's settings to an empty registry, and load
 * each layer. `player_path` receives where the player's file is saved, which
 * the caller frees with tb_str_free(), or stays as it was when there is none.
 * Returns EXIT_SUCCESS, or TB_CLI_EXIT_USAGE, having said why, for a value the
 * command line gave that is refused. */
int tb_host_layers_load(const tb_host_layers *layers, tb_settings *settings,
                        tb_engine_settings *engine, tb_host_settings *host, char **player_path);

#endif
