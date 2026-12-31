/* The Metal backend's acceleration structures, on an Apple GPU with argument buffers of
 * tier 2 and macOS 14, whose top structures take their instances from a buffer. */
#include "metal_internal.h"

#include "badger/assert.h"

#include <string.h>

/* MTLAccelerationStructureUsage. */
#define METAL_USAGE_REFIT 1ul
#define METAL_USAGE_PREFER_FAST_BUILD 2ul
/* MTLAttributeFormatFloat3. */
#define METAL_FORMAT_FLOAT3 30ul
/* MTLAccelerationStructureInstanceDescriptorTypeIndirect. */
#define METAL_INSTANCES_INDIRECT 3ul
/* MTLGPUFamilyApple7, the M1's, is the first of a Mac's; Apple9, the M3's, is the first
 * with hardware for rays. */
#define METAL_FAMILY_MAC 1007l
#define METAL_FAMILY_RAY_HARDWARE 1009l

/* MTLAccelerationStructureInstanceOptions. */
#define METAL_INSTANCE_TWO_SIDED 1u
#define METAL_INSTANCE_COUNTER_CLOCKWISE 2u
#define METAL_INSTANCE_NOT_OPAQUE 8u

/* MTLIndirectAccelerationStructureInstanceDescriptor. */
typedef struct metal_instance
{
    float transform[4][3]; /* columns, where the interface has rows */
    uint32_t options;
    uint32_t mask;
    uint32_t function_table_offset;
    uint32_t id;
    uint64_t structure;
} metal_instance;
TB_STATIC_ASSERT(sizeof(metal_instance) == 72, "an instance as Metal reads it");
TB_STATIC_ASSERT(sizeof(metal_instance) <= TB_RHI_RAY_INSTANCE_BYTES,
                 "room for an instance of Metal's");

/* MTLAccelerationStructureSizes. */
typedef struct metal_sizes
{
    unsigned long bytes;
    unsigned long build_scratch;
    unsigned long refit_scratch;
} metal_sizes;

/* coverage-off: CI's Macs cannot trace rays */
void tb_metal_rays_open(tb_metal_device *d, tb_rhi_device_info *info)
{
    typedef bool (*answers)(void *, void *);

    if (!d->argument_buffers ||
        d->get_class("MTLIndirectInstanceAccelerationStructureDescriptor") == NULL ||
        !((answers)d->send)(d->gpu, d->selector("supportsRaytracing")) ||
        !((answers)d->send)(d->gpu, d->selector("supportsRaytracingFromRender")) ||
        !TB_METAL_METHOD(d, bool, long)(d->gpu, d->selector("supportsFamily:"), METAL_FAMILY_MAC))
    {
        return;
    }
    info->features |= TB_RHI_FEATURE_RAY_QUERY;
    info->rays_in_shaders = !TB_METAL_METHOD(d, bool, long)(d->gpu, d->selector("supportsFamily:"),
                                                            METAL_FAMILY_RAY_HARDWARE);
}

static void *metal_triangles(tb_metal_device *d, const tb_rhi_ray_geometry_ref *ref)
{
    const tb_rhi_ray_geometry *const from = ref->geometry;
    void *const to = tb_metal_get(
        d, d->get_class("MTLAccelerationStructureTriangleGeometryDescriptor"), "descriptor");

    tb_metal_set(d, to, "setVertexBuffer:", ref->vertices);
    tb_metal_number(d, to, "setVertexBufferOffset:", from->vertex_offset);
    tb_metal_number(d, to, "setVertexStride:", from->vertex_stride);
    tb_metal_number(d, to, "setVertexFormat:", METAL_FORMAT_FLOAT3);
    tb_metal_set(d, to, "setIndexBuffer:", ref->indices);
    tb_metal_number(d, to, "setIndexBufferOffset:", from->index_offset);
    tb_metal_number(d, to,
                    "setIndexType:", from->index_format == TB_RHI_FORMAT_R16_UINT ? 0ul : 1ul);
    tb_metal_number(d, to, "setTriangleCount:", from->index_count / 3u);
    TB_METAL_METHOD(d, void, bool)(to, d->selector("setOpaque:"), from->opaque);
    return to;
}

/* What a build is described by, which the caller's pool frees. */
static void *metal_describe(tb_metal_device *d, const tb_rhi_acceleration_ref *ref)
{
    void *const desc =
        tb_metal_get(d,
                     d->get_class(ref->top ? "MTLInstanceAccelerationStructureDescriptor"
                                           : "MTLPrimitiveAccelerationStructureDescriptor"),
                     "descriptor");
    unsigned long usage = 0;

    usage |= (ref->flags & TB_RHI_ACCELERATION_DYNAMIC) != 0 ? METAL_USAGE_PREFER_FAST_BUILD : 0ul;
    usage |= (ref->flags & TB_RHI_ACCELERATION_UPDATABLE) != 0 ? METAL_USAGE_REFIT : 0ul;
    tb_metal_number(d, desc, "setUsage:", usage);
    if (ref->top)
    {
        tb_metal_number(d, desc, "setInstanceDescriptorType:", METAL_INSTANCES_INDIRECT);
        tb_metal_number(d, desc, "setInstanceDescriptorStride:", sizeof(metal_instance));
        tb_metal_set(d, desc, "setInstanceDescriptorBuffer:", ref->instances);
        tb_metal_number(d, desc, "setInstanceDescriptorBufferOffset:", ref->instance_offset);
        tb_metal_number(d, desc, "setInstanceCount:", ref->instance_count);
        return desc;
    }
    void *geometries[TB_RHI_RAY_MAX_GEOMETRIES] = {0};
    for (uint32_t index = 0; index < ref->geometry_count; index++)
    {
        geometries[index] = metal_triangles(d, &ref->geometries[index]);
    }
    tb_metal_set(d, desc, "setGeometryDescriptors:",
                 TB_METAL_METHOD(d, void *, void *const *, unsigned long)(
                     d->get_class("NSArray"), d->selector("arrayWithObjects:count:"), geometries,
                     ref->geometry_count));
    return desc;
}

static void metal_ray_sizes(void *state, const tb_rhi_acceleration_ref *ref,
                            tb_rhi_ray_sizes *sizes)
{
    tb_metal_device *const d = (tb_metal_device *)state;
    void *const pool = d->pool_push();
    const metal_sizes found = TB_METAL_METHOD(d, metal_sizes, void *)(
        d->gpu, d->selector("accelerationStructureSizesWithDescriptor:"), metal_describe(d, ref));

    sizes->bytes = found.bytes;
    sizes->build_scratch = found.build_scratch;
    sizes->update_scratch =
        (ref->flags & TB_RHI_ACCELERATION_UPDATABLE) != 0 ? found.refit_scratch : 0;
    d->pool_pop(pool);
}

static tb_rhi_result metal_ray_create(void *state, const tb_rhi_acceleration_kept *kept,
                                      const char *name, tb_rhi_indices indices, void **object,
                                      tb_rhi_error *error)
{
    tb_metal_device *const d = (tb_metal_device *)state;

    (void)name;
    *object = TB_METAL_METHOD(d, void *, unsigned long)(
        d->gpu, d->selector("newAccelerationStructureWithSize:"), kept->bytes);
    if (*object == NULL)
    {
        return tb_rhi_fail(error, TB_RHI_OUT_OF_MEMORY,
                           "Metal could not allocate an acceleration structure");
    }
    if (kept->max_instances != 0)
    {
        tb_metal_heap_add(d, *object, *object, TB_MSL_ACCELERATIONS, indices.read, 1);
    }
    else
    {
        tb_metal_resident_add(d, *object);
    }
    return TB_RHI_OK;
}

static void metal_ray_instance(void *state, const tb_rhi_ray_instance *instance, const void *bottom,
                               uint8_t *bytes)
{
    tb_metal_device *const d = (tb_metal_device *)state;
    metal_instance written = {
        .mask = instance->mask,
        .id = instance->id,
        .structure = tb_metal_resource_id(d, bottom),
    };

    written.options |= instance->two_sided ? METAL_INSTANCE_TWO_SIDED : 0u;
    /* The API sees a triangle in left-handed coordinates, where it is wound the other way. */
    written.options |= !instance->counter_clockwise ? METAL_INSTANCE_COUNTER_CLOCKWISE : 0u;
    written.options |= instance->cut_out ? METAL_INSTANCE_NOT_OPAQUE : 0u;
    for (size_t row = 0; row < 3; row++)
    {
        for (size_t column = 0; column < 4; column++)
        {
            written.transform[column][row] = instance->transform[row][column];
        }
    }
    memcpy(bytes, &written, sizeof(written));
}

static void metal_cmd_build(void *list, const tb_rhi_acceleration_ref *ref, void *target,
                            void *scratch, uint64_t scratch_offset, bool update)
{
    tb_metal_timing *timing = NULL;
    tb_metal_device *const d = tb_metal_list_device(list, &timing);
    void *const pool = d->pool_push();
    void *const desc = metal_describe(d, ref);
    void *const encoder = tb_metal_timing_encoder(d, timing, tb_metal_list_commands(list),
                                                  TB_METAL_ENCODER_ACCELERATION);

    if (ref->top)
    {
        tb_metal_declare_bottoms(d, encoder);
    }
    if (update)
    {
        TB_METAL_METHOD(d, void, void *, void *, void *, void *, unsigned long)(
            encoder,
            d->selector("refitAccelerationStructure:descriptor:destination:scratchBuffer:"
                        "scratchBufferOffset:"),
            target, desc, target, scratch, scratch_offset);
    }
    else
    {
        TB_METAL_METHOD(d, void, void *, void *, void *, unsigned long)(
            encoder,
            d->selector("buildAccelerationStructure:descriptor:scratchBuffer:scratchBufferOffset:"),
            target, desc, scratch, scratch_offset);
    }
    tb_metal_call(d, encoder, "endEncoding");
    d->pool_pop(pool);
}

/* Metal follows by itself which encoders read what another built. */
static void metal_cmd_ray_barrier(void *list)
{
    (void)list;
}

/* coverage-on */

const tb_rhi_ray_table tb_metal_rays = {.instance_bytes = sizeof(metal_instance),
                                        .sizes = metal_ray_sizes,
                                        .create = metal_ray_create,
                                        .destroy = tb_metal_resource_destroy,
                                        .instance = metal_ray_instance,
                                        .cmd_build = metal_cmd_build,
                                        .cmd_barrier = metal_cmd_ray_barrier};
