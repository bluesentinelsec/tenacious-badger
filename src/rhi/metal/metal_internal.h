/* Objective-C method calls use the method's exact C ABI, including 64-bit
 * NSUInteger and by-value structs. No framework contributes a link dependency. */
#ifndef TB_METAL_INTERNAL_H
#define TB_METAL_INTERNAL_H
#include "../../shader/shader_msl_bindings.h"
#include "../rhi_backend.h"
#include "badger/array.h"
#include "badger/library.h"
#include "badger/log.h"
#include "badger/thread.h"

/* What encoders are told of, for shaders to reach. */
typedef struct tb_metal_resident
{
    void *owner;
    void *resource;
    tb_msl_heap heap; /* TB_MSL_HEAP_COUNT for one reached through another: a bottom
                         acceleration structure, which has no index */
    uint32_t index;
    unsigned long usage;
} tb_metal_resident;

/* The sample buffers a device has (metal_timing.c). */
#define TB_METAL_SAMPLE_BUFFERS 2

/* The samples a list's encoders take and the timestamps asked of it. */
typedef struct tb_metal_timing tb_metal_timing;

typedef struct tb_metal_device
{
    tb_library *metal;
    tb_library *objc;
    void *(*get_class)(const char *);
    void *(*selector)(const char *);
    tb_library_function send;
    void *(*pool_push)(void);
    void (*pool_pop)(void *);
    void *gpu;
    void *queue;
    bool argument_buffers;
    void *heaps[TB_MSL_HEAP_COUNT];
    uint64_t *entries[TB_MSL_HEAP_COUNT];
    tb_array *residents;
    uint64_t resident_changes; /* grows as a resident comes: what is declared is then too little */
    tb_mutex lock;
    tb_array *running; /* what the queue has not been seen to finish (metal_queue.c) */
    uint64_t completed;
    bool lost;
    void *sample_buffers[TB_METAL_SAMPLE_BUFFERS]; /* the first is NULL without a clock */
    uint64_t sample_chunks;                        /* a bit for each part of them that is free */
    uint64_t last_end; /* when the GPU finished the last list read, by its clock */
    tb_log *log;       /* the options', borrowed; NULL for none */
} tb_metal_device;

typedef struct tb_metal_bindings
{
    uint32_t count;
    tb_msl_slot slots[TB_MSL_MAX_SLOTS];
} tb_metal_bindings;

typedef struct tb_metal_pipeline
{
    void *state;
    tb_metal_bindings stages[3];
    unsigned long primitive;
    void *depth;
    unsigned long cull;
    unsigned long winding;
    bool wireframe;
    float bias;
    float slope;
    unsigned long group[3];
} tb_metal_pipeline;

/* Cast objc_msgSend to a fixed method signature before passing arguments:
 * using variadic dispatch passes them on the stack on Apple silicon. */
#define TB_METAL_METHOD(d, result, ...) ((result (*)(void *, void *, __VA_ARGS__))(d)->send)
static inline void *tb_metal_get(tb_metal_device *d, void *object, const char *method)
{
    return ((void *(*)(void *, void *))d->send)(object, d->selector(method));
}
static inline void tb_metal_call(tb_metal_device *d, void *object, const char *method)
{
    ((void (*)(void *, void *))d->send)(object, d->selector(method));
}
static inline void tb_metal_set(tb_metal_device *d, void *object, const char *method, void *value)
{
    TB_METAL_METHOD(d, void, void *)(object, d->selector(method), value);
}
static inline void tb_metal_number(tb_metal_device *d, void *object, const char *method,
                                   unsigned long value)
{
    TB_METAL_METHOD(d, void, unsigned long)(object, d->selector(method), value);
}
static inline void *tb_metal_color(tb_metal_device *d, void *desc, unsigned long index)
{
    return TB_METAL_METHOD(d, void *, unsigned long)(
        tb_metal_get(d, desc, "colorAttachments"), d->selector("objectAtIndexedSubscript:"), index);
}

extern const tb_rhi_backend_table tb_rhi_metal_backend;
tb_rhi_result tb_metal_device_create(struct tb_window *window, const tb_rhi_device_options *options,
                                     void **state, tb_rhi_device_info *info, tb_rhi_error *error);
void tb_metal_device_destroy(void *state);
/* Keeping what the queue runs: opened before the first commit, and closed without
 * waiting for what still runs, which Metal keeps until it is done. */
void tb_metal_queue_open(tb_metal_device *d);
void tb_metal_queue_close(tb_metal_device *d);
/* Commit a command buffer, or NULL for none, and return without waiting for it.
 * Once it and all before it are done, submission `completes` is; 0 for none.
 * Takes `timing`, NULL for none, and writes its timestamps before then.
 * Thread-safe. */
void tb_metal_queue_commit(tb_metal_device *d, void *commands, tb_metal_timing *timing,
                           uint64_t completes);
/* Whether something the queue ran has failed; the reason is then in the log. */
bool tb_metal_queue_lost(tb_metal_device *d);
/* Make the sample buffers, and give the clock's ticks a second; 0 where the GPU
 * has no clock to read. */
uint64_t tb_metal_timing_open(tb_metal_device *d);
void tb_metal_timing_close(tb_metal_device *d);
/* A list's timing, or NULL on a device without a clock. */
tb_metal_timing *tb_metal_timing_create(const tb_metal_device *d);
/* Free it and nothing of the device's, whose sample buffers go with it. */
void tb_metal_timing_destroy(tb_metal_device *d, tb_metal_timing *timing);
/* Free the timing of a list that never ran. */
void tb_metal_timing_discard(tb_metal_device *d, tb_metal_timing *timing);
/* Have the render pass of a descriptor sample its ends; nothing for a NULL timing. */
void tb_metal_timing_render(tb_metal_device *d, tb_metal_timing *timing, void *desc);
typedef enum tb_metal_encoder
{
    TB_METAL_ENCODER_COMPUTE,
    TB_METAL_ENCODER_BLIT,
    TB_METAL_ENCODER_ACCELERATION
} tb_metal_encoder;
/* Begin an encoder that samples its ends; a plain one for a NULL timing. */
void *tb_metal_timing_encoder(tb_metal_device *d, tb_metal_timing *timing, void *commands,
                              tb_metal_encoder kind);
void tb_metal_timing_stamp(tb_metal_device *d, tb_metal_timing *timing, void *dest,
                           uint64_t offset);
/* Write the timestamps of a list the GPU is done with, and free its timing. Called
 * under the lock, a list after another in the order they were committed. */
void tb_metal_timing_finish(tb_metal_device *d, tb_metal_timing *timing);
tb_rhi_result tb_metal_buffer_create(void *state, const tb_rhi_buffer_desc *desc,
                                     tb_rhi_indices indices, void **object, tb_rhi_error *error);
void tb_metal_buffer_write(void *state, void *object, uint64_t offset, const void *data,
                           size_t size);
void tb_metal_buffer_read(void *state, void *object, uint64_t offset, void *data, size_t size);
tb_rhi_result tb_metal_texture_create(void *state, const tb_rhi_texture_desc *desc,
                                      tb_rhi_indices indices, void **object, tb_rhi_error *error);
tb_rhi_result tb_metal_shader_create(void *state, const tb_rhi_shader_desc *desc, void **object,
                                     tb_rhi_error *error);
tb_rhi_result tb_metal_graphics_pipeline_create(void *state,
                                                const tb_rhi_graphics_pipeline_ref *pipeline,
                                                void **object, tb_rhi_error *error);
void tb_metal_pipeline_destroy(void *state, void *object);
void *tb_metal_list_begin(void *state);
void tb_metal_list_discard(void *state, void *list);
/* A list's id<MTLCommandBuffer>, borrowed. */
void *tb_metal_list_commands(void *list);
/* A list's device and its timing, both borrowed. */
tb_metal_device *tb_metal_list_device(void *list, tb_metal_timing **timing);
tb_rhi_result tb_metal_submit(void *state, void *const *lists, size_t count, uint64_t submission);
uint64_t tb_metal_completed(void *state);
tb_rhi_result tb_metal_wait(void *state, uint64_t submission);
void tb_metal_cmd_barriers(void *list, const tb_rhi_barrier_ref *barriers, size_t count);
void tb_metal_cmd_begin_pass(void *list, const tb_rhi_pass_ref *pass);
void tb_metal_cmd_end_pass(void *list);
void tb_metal_cmd_viewport(void *list, float x, float y, float width, float height,
                           float near_depth, float far_depth);
void tb_metal_cmd_scissor(void *list, tb_rhi_rect rect);
void tb_metal_cmd_pipeline(void *list, void *pipeline, bool compute);
void tb_metal_cmd_push_constants(void *list, const void *data, size_t size);
void tb_metal_cmd_constant_buffer(void *list, uint32_t slot, void *buffer, uint64_t offset);
void tb_metal_cmd_draw(void *list, uint32_t vertices, uint32_t instances, uint32_t first_vertex,
                       uint32_t first_instance);
void tb_metal_cmd_copy_buffer(void *list, void *dest, uint64_t dest_offset, void *source,
                              uint64_t source_offset, uint64_t size);
void tb_metal_cmd_copy_buffer_to_texture(void *list, const tb_rhi_texture_copy_ref *copy);
void tb_metal_cmd_copy_texture_to_buffer(void *list, const tb_rhi_texture_copy_ref *copy);
void tb_metal_cmd_timestamp(void *list, void *dest, uint64_t dest_offset);
void tb_metal_cmd_begin_marker(void *list, const char *name);
void tb_metal_cmd_end_marker(void *list);
void tb_metal_release(void *state, void *object);
tb_rhi_result tb_metal_swap_chain_create(void *state, struct tb_window *window,
                                         const tb_rhi_swap_chain_desc *desc, void **chain,
                                         tb_rhi_swap_chain_images *images, tb_rhi_error *error);
void tb_metal_display_of(void *state, struct tb_window *window, tb_rhi_display *display);
void tb_metal_swap_chain_destroy(void *state, void *chain);
uint32_t tb_metal_swap_chain_current(void *state, void *chain);
tb_rhi_result tb_metal_swap_chain_present(void *state, void *chain);
tb_rhi_result tb_metal_swap_chain_resize(void *state, void *chain, uint32_t width, uint32_t height,
                                         bool vsync, tb_rhi_swap_chain_images *images,
                                         tb_rhi_error *error);
bool tb_metal_read_bindings(const tb_rhi_shader_desc *shader, tb_metal_bindings *bindings);
void *tb_metal_resource_at(tb_metal_device *d, tb_msl_heap heap, uint32_t index);
bool tb_metal_heaps_create(tb_metal_device *device);
void tb_metal_heaps_destroy(tb_metal_device *device);
void tb_metal_heap_add(tb_metal_device *device, void *owner, void *resource, tb_msl_heap heap,
                       uint32_t index, unsigned long usage);
/* Tell encoders of a bottom acceleration structure, until it is destroyed. */
void tb_metal_resident_add(tb_metal_device *device, void *resource);
/* Tell an encoder of every bottom acceleration structure. */
void tb_metal_declare_bottoms(tb_metal_device *device, void *encoder);
/* What a resource but a buffer is named by on the GPU. */
uint64_t tb_metal_resource_id(tb_metal_device *device, const void *resource);
extern const tb_rhi_ray_table tb_metal_rays;
/* Say of a device whether it traces rays, and in hardware. */
void tb_metal_rays_open(tb_metal_device *device, tb_rhi_device_info *info);
void tb_metal_sampler_destroy(void *state, void *object);
void tb_metal_resource_destroy(void *state, void *object);
tb_rhi_result tb_metal_sampler_create(void *state, const tb_rhi_sampler_desc *desc,
                                      tb_rhi_indices indices, void **object, tb_rhi_error *error);
tb_rhi_result tb_metal_compute_pipeline_create(void *state,
                                               const tb_rhi_compute_pipeline_desc *desc,
                                               void *shader, const tb_rhi_shader_desc *shader_desc,
                                               void **object, tb_rhi_error *error);
void tb_metal_cmd_dispatch(void *list, uint32_t x, uint32_t y, uint32_t z);
void tb_metal_cmd_index_buffer(void *list, void *buffer, uint64_t offset, uint64_t size,
                               tb_rhi_format format);
void tb_metal_cmd_vertex_buffer(void *list, uint32_t slot, void *buffer, uint64_t offset,
                                uint64_t size, uint32_t stride);
void tb_metal_cmd_draw_indexed(void *list, uint32_t indices, uint32_t instances, uint32_t first,
                               int32_t vertex, uint32_t instance);
unsigned long tb_metal_pixel_format(tb_rhi_format format);
#endif
