/* A level as a file: JSON, written whole and read whole. A level that
 * cannot be read leaves the world as it was, and says why. */
#ifndef LEVEL_FILE_H
#define LEVEL_FILE_H

#include "level_world.h"

#include "badger/stream.h"

/* The format's version, as "badger_level" holds it. */
#define LEVEL_FILE_VERSION 1

/* Why a level was not read or written; empty when it was. */
typedef struct level_file_error
{
    char message[192];
} level_file_error;

/* Write a world as JSON to a stream. False when the stream refused it. */
bool level_save(const level_world *world, tb_stream *sink);
/* Read a level into a world, replacing all it holds. On failure the world
 * is as it was, and `error`, when given, says why. */
bool level_load(level_world *world, const char *text, size_t length, level_file_error *error);

/* The same, to and from a file: its directory is made when it is not
 * there, and the file is replaced whole. */
bool level_save_file(const level_world *world, const char *path, level_file_error *error);
bool level_load_file(level_world *world, const char *path, level_file_error *error);

/* Where a level of a name is kept for a program, in the user's data:
 * `<data>/<application>/levels/<name>.json`. False when the user has no
 * such place, or the path does not fit. */
bool level_file_path(const char *application, const char *name, char *path, size_t capacity);

#endif
