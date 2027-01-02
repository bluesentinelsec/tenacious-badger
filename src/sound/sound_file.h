/* Private to the engine: how files of sound (instruments, effects and what joins them) hold
 * parameters. What is shared is the table, its checks, its JSON, its compact form and its
 * migration. */
#ifndef TB_SOUND_SOUND_FILE_H
#define TB_SOUND_SOUND_FILE_H

#include "badger/arena.h"
#include "badger/json.h"
#include "badger/sound_parameter.h"
#include "badger/stream.h"

/* Bytes of a name that files use, with its end. */
#define TB_SOUND_NAME_SIZE 32
/* The most parameters of one table. */
#define TB_SOUND_MOST_VALUES 256

/* The parameters of one thing: those that all of its sort have, and then its type's own. */
typedef struct tb_sound_table
{
    const char *owner; /* What it is called in a message. */
    const tb_sound_parameter *shared;
    size_t shared_count;
    const tb_sound_parameter *own;
    size_t own_count;
    uint32_t version;
    tb_sound_migrate *migrate;
} tb_sound_table;

size_t tb_sound_table_count(const tb_sound_table *table);
const tb_sound_parameter *tb_sound_table_at(const tb_sound_table *table, size_t index);
/* The number of a name, or the count. */
size_t tb_sound_table_find(const tb_sound_table *table, const char *name, size_t length);
/* Every parameter as it is unless it is set. */
void tb_sound_table_reset(const tb_sound_table *table, float *values);

/* Whether a name is one that files may have: `a-z 0-9 _`, and short enough. */
bool tb_sound_name_is_right(const char *name, size_t length);
/* Whether a type's own parameters are right, and none is named as one that all have. */
bool tb_sound_table_is_right(const tb_sound_table *table);

/* A value `share` of the way from where it is to where it goes. What counts in whole numbers goes
 * at once, and so does what is as good as there. */
float tb_sound_parameter_approach(const tb_sound_parameter *parameter, float now, float target,
                                  float share);

typedef enum tb_sound_file_status
{
    TB_SOUND_FILE_OK,
    TB_SOUND_FILE_MALFORMED,
    TB_SOUND_FILE_NOT_FOUND,
    TB_SOUND_FILE_UNSUPPORTED,
    TB_SOUND_FILE_TOO_LARGE
} tb_sound_file_status;

/* A text being read, and the first thing wrong with it. */
typedef struct tb_sound_reader
{
    const char *text;
    size_t length;
    tb_sound_file_error *error; /* Never NULL. */
    tb_sound_file_status status;
} tb_sound_reader;

/* Says what is wrong at a byte of the text. Returns false, for its caller to return. */
bool tb_sound_fail(tb_sound_reader *in, tb_sound_file_status status, size_t offset,
                   const char *where, const char *format, ...);

/* Each of these says what is wrong, and where, when it returns false. */
bool tb_sound_read_number(tb_sound_reader *in, const tb_json_value *value, const char *where,
                          double least, double most, double *number);
/* Two numbers from 0, the first not above the second. */
bool tb_sound_read_pair(tb_sound_reader *in, const tb_json_value *value, const char *where,
                        double most, float *low, float *high);
/* An object of parameters, of `version` of the table's type; what it does not name is left. */
bool tb_sound_read_values(tb_sound_reader *in, const tb_json_value *object, const char *where,
                          const tb_sound_table *table, uint32_t version, float *values);
/* The root of a document whose "format" is `format` and whose "version" is at most `version`; NULL
 * when it is not one. What it has beside them is its caller's to read. */
const tb_json_value *tb_sound_read_root(tb_sound_reader *in, tb_arena *arena, const char *format,
                                        uint32_t version);

/* A string's text; NULL for any other type, a number's digits among them. */
const char *tb_sound_string_of(const tb_json_value *value, size_t *length);
bool tb_sound_key_is(const char *key, size_t length, const char *name);

void tb_sound_write_key(tb_json_writer *out, const char *key);
void tb_sound_write_text(tb_json_writer *out, const char *key, const char *text);
/* In the fewest digits that read back the same. */
void tb_sound_write_number(tb_json_writer *out, float value);
/* An object of every parameter, in the order of the table. */
void tb_sound_write_values(tb_json_writer *out, const tb_sound_table *table, const float *values);

/* The compact form: little-endian, and each fails once and then does nothing. */
typedef struct tb_sound_packer
{
    tb_stream *sink;
    bool failed;
} tb_sound_packer;

void tb_sound_pack(tb_sound_packer *out, const void *bytes, size_t length);
void tb_sound_pack_number(tb_sound_packer *out, uint32_t value, size_t size);
void tb_sound_pack_float(tb_sound_packer *out, float value);
/* A text of less than 256 bytes. */
void tb_sound_pack_text(tb_sound_packer *out, const char *text);
/* Only what is not as it is unless set, by number: a type adds parameters at the end of its table,
 * and raises its version when it changes any other way. */
void tb_sound_pack_values(tb_sound_packer *out, const tb_sound_table *table, const float *values);

typedef struct tb_sound_unpacker
{
    const unsigned char *bytes;
    size_t length;
    size_t at;
    bool failed; /* It ended too soon. */
} tb_sound_unpacker;

/* The next bytes, or NULL when there are not as many. */
const unsigned char *tb_sound_unpack(tb_sound_unpacker *in, size_t length);
uint32_t tb_sound_unpack_number(tb_sound_unpacker *in, size_t size);
float tb_sound_unpack_float(tb_sound_unpacker *in);
/* A text into `text`, which holds `size` bytes with its end. */
bool tb_sound_unpack_text(tb_sound_unpacker *in, char *text, size_t size);
bool tb_sound_unpack_values(tb_sound_unpacker *in, const tb_sound_table *table, float *values);

#endif
