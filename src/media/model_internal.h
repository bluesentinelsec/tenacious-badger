/* What the sources of the models share: a model's memory, and the state of
 * reading one glTF file. */
#ifndef TB_MODEL_INTERNAL_H
#define TB_MODEL_INTERNAL_H

#include "badger/arena.h"
#include "badger/json.h"
#include "badger/model.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Elements of an array. */
#define TB_GLTF_COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))

/* A block of a model's memory: its header, then the bytes. */
typedef struct tb_model_block tb_model_block;

struct tb_model
{
    tb_allocator allocator;
    tb_model_block *blocks; /* all it allocated, the newest first */
    tb_model_contents contents;
    tb_bitmap **bitmaps; /* one for each image; what the contents' are views of */
    tb_skeleton *skeleton;
    tb_anim_clip **clips;
};

/* Bytes of a file: a buffer, or a view of one. */
typedef struct tb_gltf_span
{
    const uint8_t *bytes;
    size_t length;
    size_t stride; /* of a view: 0 for packed */
} tb_gltf_span;

/* The state of reading one file. */
typedef struct tb_gltf
{
    tb_model *model;    /* what is made */
    tb_model *scratch;  /* memory that ends with the reading */
    struct tb_vfs *vfs; /* where files it names are, or NULL for the file system */
    const char *name;   /* the file, or NULL */
    uint64_t max_bytes;
    uint64_t values_left; /* numbers it may still read */
    bool no_images;
    const tb_json_value *root; /* the document's top object */
    const uint8_t *binary;     /* a .glb's binary chunk, or NULL */
    size_t binary_length;
    tb_gltf_span *buffers;
    size_t buffer_count;
    tb_gltf_span *views;
    size_t view_count;
    uint32_t *node_index; /* the file's node to the model's */
    size_t node_count;
    tb_model_error *error;
} tb_gltf;

/* Zeroed memory that lives as long as the model; NULL when there is none, or
 * the size overflows. */
void *tb_model_alloc(tb_model *model, size_t count, size_t size);

/* Release a model's blocks and nothing else. */
void tb_model_free_blocks(tb_model *model);

/* Fill the error, "<name>: <where>[<index>]: <reason>", and return the
 * result. `where` is NULL for the file as a whole. */
tb_model_result tb_gltf_fail(tb_gltf *gltf, tb_model_result result, const char *where, size_t index,
                             const char *reason);

/* As tb_gltf_fail(), for memory that ran out. */
tb_model_result tb_gltf_no_memory(tb_gltf *gltf);

/* Read a file named by the document, or the document itself: from the VFS or
 * the file system, into memory of the reading. */
tb_model_result tb_model_read_file(tb_gltf *gltf, const char *path, const uint8_t **bytes,
                                   size_t *length);

/* ---------------------------------------------------------------------------
 * The document (model_gltf.c).
 * ------------------------------------------------------------------------- */

/* A member of an object by a C string, or NULL. */
const tb_json_value *tb_gltf_get(const tb_json_value *object, const char *key);
/* A member that is an array, and its length; NULL and 0 when it is not one. */
const tb_json_value *tb_gltf_array(const tb_json_value *object, const char *key, size_t *count);
/* A member as an index below `count`; absent is TB_MODEL_NONE. False when it
 * is anything else. */
bool tb_gltf_index(const tb_json_value *object, const char *key, size_t count, uint32_t *index);
/* A member as a whole number to 2^40; absent is `fallback`. False when it is
 * anything else. */
bool tb_gltf_size(const tb_json_value *object, const char *key, size_t fallback, size_t *size);
/* A member as numbers, exactly `count`; absent leaves them. False when it is
 * anything else or not finite. A count of 1 is a number, not an array. */
bool tb_gltf_floats(const tb_json_value *object, const char *key, float *values, size_t count);
/* A member as a boolean; absent, or of another type, is false. */
bool tb_gltf_flag(const tb_json_value *object, const char *key);
/* Whether a member is a string equal to `text`. */
bool tb_gltf_is(const tb_json_value *object, const char *key, const char *text);
/* A copy of an object's name in the model's memory; "" when it has none, and
 * NULL for no memory. */
const char *tb_gltf_name(tb_gltf *gltf, const tb_json_value *object);

/* The bytes of a URI: a data URI decoded, or a file beside the document, in
 * memory of the reading. */
tb_model_result tb_gltf_read_uri(tb_gltf *gltf, const char *where, size_t index,
                                 const tb_json_value *uri, const uint8_t **bytes, size_t *length);

/* Read a whole document into the model. */
tb_model_result tb_gltf_read(tb_gltf *gltf, const uint8_t *bytes, size_t length);

/* ---------------------------------------------------------------------------
 * Buffers and accessors (model_gltf_accessor.c).
 * ------------------------------------------------------------------------- */

tb_model_result tb_gltf_read_buffers(tb_gltf *gltf);

/* An accessor's elements as floats, `components` each, normalized integers
 * brought to their range, in memory of `owner`: the model or the reading. An
 * accessor of another count of components is malformed. */
tb_model_result tb_gltf_read_floats(tb_gltf *gltf, tb_model *owner, uint32_t accessor,
                                    unsigned components, float **values, size_t *count);
/* As whole numbers, from unsigned integers alone. */
tb_model_result tb_gltf_read_integers(tb_gltf *gltf, tb_model *owner, uint32_t accessor,
                                      unsigned components, uint32_t **values, size_t *count);
/* The components of an accessor's elements, or 0 for one that is not there. */
unsigned tb_gltf_components(const tb_gltf *gltf, uint32_t accessor);

/* ---------------------------------------------------------------------------
 * What a file holds.
 * ------------------------------------------------------------------------- */

tb_model_result tb_gltf_read_images(tb_gltf *gltf);     /* model_gltf_material.c */
tb_model_result tb_gltf_read_materials(tb_gltf *gltf);  /* model_gltf_material.c */
tb_model_result tb_gltf_read_meshes(tb_gltf *gltf);     /* model_gltf_mesh.c */
tb_model_result tb_gltf_read_nodes(tb_gltf *gltf);      /* model_gltf_scene.c */
tb_model_result tb_gltf_read_skins(tb_gltf *gltf);      /* model_gltf_scene.c */
tb_model_result tb_gltf_read_animations(tb_gltf *gltf); /* model_gltf_scene.c */
/* The bounds of what is shown at rest; after all of the above. */
tb_model_result tb_gltf_measure(tb_gltf *gltf); /* model_gltf_scene.c */

#endif
