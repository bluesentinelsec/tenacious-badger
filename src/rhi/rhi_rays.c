/* Acceleration structures, whatever the backend: their handles and indices,
 * and the contracts of a build, checked before the backend sees it. */
#include "badger/rhi_rays.h"

#include "rhi_internal.h"

#include "badger/assert.h"

static bool tb_rhi_traces(const tb_rhi_device *device)
{
    return device->table->rays != NULL && (device->info.features & TB_RHI_FEATURE_RAY_QUERY) != 0;
}

static void tb_rhi_acceleration_check(const tb_rhi_acceleration_desc *desc)
{
    TB_ASSERT_MSG((desc->max_instances != 0) != (desc->geometry_count != 0),
                  "an acceleration structure is of geometries or of instances");
    TB_ASSERT_MSG(desc->geometry_count <= TB_RHI_RAY_MAX_GEOMETRIES, "too many geometries");
    TB_ASSERT_MSG(desc->geometry_count == 0 || desc->geometries != NULL, "geometries missing");
}

static void tb_rhi_geometry_check(const tb_rhi_ray_geometry *geometry)
{
    TB_ASSERT_MSG(geometry->index_format == TB_RHI_FORMAT_R16_UINT ||
                      geometry->index_format == TB_RHI_FORMAT_R32_UINT,
                  "indices of 16 or 32 bits");
    TB_ASSERT_MSG(geometry->index_count % 3u == 0, "three indices to a triangle");
    TB_ASSERT_MSG(geometry->vertex_stride % 4u == 0 && geometry->vertex_offset % 4u == 0,
                  "positions on whole floats");
}

static void *tb_rhi_geometry_buffer(tb_rhi_device *device, tb_rhi_buffer buffer)
{
    return tb_rhi_slot_of(device, TB_RHI_KIND_BUFFER, buffer.index, buffer.generation)->object;
}

void tb_rhi_acceleration_sizes(tb_rhi_device *device, const tb_rhi_acceleration_desc *desc,
                               tb_rhi_ray_sizes *sizes)
{
    tb_rhi_ray_geometry_ref geometries[TB_RHI_RAY_MAX_GEOMETRIES] = TB_ZERO;
    tb_rhi_acceleration_ref ref = {0};

    TB_ASSERT(device != NULL && desc != NULL && sizes != NULL);
    TB_ASSERT_MSG(tb_rhi_traces(device), "acceleration structures on a device without them");
    tb_rhi_acceleration_check(desc);
    for (uint32_t index = 0; index < desc->geometry_count; index++)
    {
        tb_rhi_geometry_check(&desc->geometries[index]);
        geometries[index].geometry = &desc->geometries[index];
    }
    ref.geometries = geometries;
    ref.geometry_count = desc->geometry_count;
    ref.instance_count = desc->max_instances;
    ref.top = desc->max_instances != 0;
    ref.flags = desc->flags;
    device->table->rays->sizes(device->state, &ref, sizes);
}

tb_rhi_result tb_rhi_acceleration_create(tb_rhi_device *device,
                                         const tb_rhi_acceleration_desc *desc,
                                         tb_rhi_acceleration *acceleration, tb_rhi_error *error)
{
    tb_rhi_ray_sizes sizes = {0};
    tb_rhi_acceleration_kept kept = {0};
    tb_rhi_indices indices = {0};
    void *object = NULL;
    tb_rhi_slot *slot = NULL;
    tb_rhi_result result = TB_RHI_OK;

    TB_ASSERT(device != NULL && desc != NULL && acceleration != NULL);
    *acceleration = TB_LITERAL(tb_rhi_acceleration){0};
    if (!tb_rhi_traces(device))
    {
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "%s on %s has no inline ray tracing",
                           tb_rhi_backend_name(device->table->backend), device->info.adapter);
    }
    tb_rhi_acceleration_sizes(device, desc, &sizes);
    kept = TB_LITERAL(tb_rhi_acceleration_kept){.bytes = sizes.bytes,
                                                .geometry_count = desc->geometry_count,
                                                .max_instances = desc->max_instances,
                                                .flags = desc->flags};
    tb_mutex_lock(&device->lock);
    result = tb_rhi_indices_take(&device->resources, kept.max_instances != 0, 0, &indices, error);
    tb_mutex_unlock(&device->lock);
    if (result != TB_RHI_OK)
    {
        return result;
    }
    result = device->table->rays->create(device->state, &kept, desc->name, indices, &object, error);
    tb_mutex_lock(&device->lock);
    if (result != TB_RHI_OK)
    {
        tb_rhi_indices_give(&device->resources, &indices);
        tb_mutex_unlock(&device->lock);
        return result;
    }
    acceleration->index =
        tb_rhi_add(device, TB_RHI_KIND_ACCELERATION, object, indices, desc->name, &slot);
    acceleration->generation = slot->generation;
    slot->desc.acceleration = kept;
    tb_mutex_unlock(&device->lock);
    tb_rhi_succeed(error);
    return TB_RHI_OK;
}

void tb_rhi_acceleration_destroy(tb_rhi_device *device, tb_rhi_acceleration acceleration)
{
    TB_ASSERT(device != NULL);
    if (acceleration.generation != 0)
    {
        tb_rhi_retire(device, TB_RHI_KIND_ACCELERATION, acceleration.index,
                      acceleration.generation);
    }
}

static const tb_rhi_slot *tb_rhi_acceleration_slot(tb_rhi_device *device,
                                                   tb_rhi_acceleration acceleration)
{
    return tb_rhi_slot_of(device, TB_RHI_KIND_ACCELERATION, acceleration.index,
                          acceleration.generation);
}

uint32_t tb_rhi_acceleration_index(tb_rhi_device *device, tb_rhi_acceleration acceleration)
{
    TB_ASSERT(device != NULL);
    return tb_rhi_acceleration_slot(device, acceleration)->indices.read;
}

void tb_rhi_ray_instances_write(tb_rhi_device *device, tb_rhi_buffer buffer, uint64_t offset,
                                const tb_rhi_ray_instance *instances, size_t count)
{
    TB_ASSERT(device != NULL && (instances != NULL || count == 0));
    TB_ASSERT_MSG(tb_rhi_traces(device), "instances on a device without ray tracing");
    TB_ASSERT_MSG(offset % TB_RHI_RAY_INSTANCE_ALIGNMENT == 0, "instances off their alignment");
    const size_t stride = device->table->rays->instance_bytes;
    TB_ASSERT(stride <= TB_RHI_RAY_INSTANCE_BYTES);
    for (size_t index = 0; index < count; index++)
    {
        uint8_t bytes[TB_RHI_RAY_INSTANCE_BYTES] = {0};
        const tb_rhi_slot *const bottom = tb_rhi_acceleration_slot(device, instances[index].bottom);
        TB_ASSERT_MSG(bottom->desc.acceleration.max_instances == 0,
                      "an instance of a top structure");
        TB_ASSERT_MSG(instances[index].id <= TB_RHI_RAY_MAX_ID, "an instance's id past 24 bits");
        device->table->rays->instance(device->state, &instances[index], bottom->object, bytes);
        tb_rhi_buffer_write(device, buffer, offset + index * stride, bytes, stride);
    }
}

/* A top structure's instances, looked up. */
static void tb_rhi_build_instances(tb_rhi_device *device, const tb_rhi_acceleration_build *build,
                                   tb_rhi_acceleration_ref *ref)
{
    const tb_rhi_slot *const instances = tb_rhi_slot_of(
        device, TB_RHI_KIND_BUFFER, build->instances.index, build->instances.generation);

    TB_ASSERT_MSG(build->instance_offset % TB_RHI_RAY_INSTANCE_ALIGNMENT == 0 &&
                      build->instance_offset <= instances->desc.buffer.size &&
                      (uint64_t)build->instance_count * TB_RHI_RAY_INSTANCE_BYTES <=
                          instances->desc.buffer.size - build->instance_offset,
                  "instances off their buffer or their alignment");
    ref->instances = instances->object;
    ref->instance_offset = build->instance_offset;
}

static void tb_rhi_build_one(tb_rhi_command_list *list, const tb_rhi_acceleration_build *build)
{
    tb_rhi_device *const device = list->device;
    const tb_rhi_slot *const target = tb_rhi_acceleration_slot(device, build->target);
    const tb_rhi_acceleration_kept *const kept = &target->desc.acceleration;
    const tb_rhi_slot *const scratch =
        tb_rhi_slot_of(device, TB_RHI_KIND_BUFFER, build->scratch.index, build->scratch.generation);
    tb_rhi_ray_geometry_ref geometries[TB_RHI_RAY_MAX_GEOMETRIES] = TB_ZERO;
    tb_rhi_acceleration_ref ref = {.geometries = geometries,
                                   .geometry_count = build->geometry_count,
                                   .top = kept->max_instances != 0,
                                   .instance_count = build->instance_count,
                                   .flags = kept->flags};

    TB_ASSERT_MSG(build->geometry_count == kept->geometry_count,
                  "a build of other geometries than the structure was made for");
    TB_ASSERT_MSG(build->instance_count <= kept->max_instances,
                  "more instances than the structure was made for");
    TB_ASSERT_MSG(!ref.top || build->instance_count != 0,
                  "a scene of no instances; one of a mask of 0 is met by no ray");
    TB_ASSERT_MSG(!build->update || (kept->flags & TB_RHI_ACCELERATION_UPDATABLE) != 0,
                  "an update of a structure not made for them");
    TB_ASSERT_MSG((scratch->desc.buffer.usage & TB_RHI_BUFFER_STORAGE) != 0,
                  "scratch that shaders could not write");
    TB_ASSERT_MSG(build->scratch_offset % TB_RHI_RAY_SCRATCH_ALIGNMENT == 0 &&
                      build->scratch_offset < scratch->desc.buffer.size,
                  "scratch off its buffer or its alignment");
    for (uint32_t index = 0; index < build->geometry_count; index++)
    {
        const tb_rhi_ray_geometry *const geometry = &build->geometries[index];
        tb_rhi_geometry_check(geometry);
        geometries[index] = TB_LITERAL(tb_rhi_ray_geometry_ref){
            .geometry = geometry,
            .vertices = tb_rhi_geometry_buffer(device, geometry->vertices),
            .indices = tb_rhi_geometry_buffer(device, geometry->indices)};
    }
    if (ref.top)
    {
        tb_rhi_build_instances(device, build, &ref);
    }
    device->table->rays->cmd_build(list->backend, &ref, target->object, scratch->object,
                                   build->scratch_offset, build->update);
}

void tb_rhi_cmd_build_accelerations(tb_rhi_command_list *list,
                                    const tb_rhi_acceleration_build *builds, size_t count)
{
    TB_ASSERT(list != NULL && (builds != NULL || count == 0));
    TB_ASSERT_MSG(!list->in_pass, "a build of an acceleration structure inside a pass");
    TB_ASSERT_MSG(tb_rhi_traces(list->device), "a build on a device without ray tracing");
    for (size_t index = 0; index < count; index++)
    {
        tb_rhi_build_one(list, &builds[index]);
    }
}

void tb_rhi_cmd_acceleration_barrier(tb_rhi_command_list *list)
{
    TB_ASSERT(list != NULL);
    TB_ASSERT_MSG(!list->in_pass, "a barrier inside a pass");
    TB_ASSERT_MSG(tb_rhi_traces(list->device), "a barrier on a device without ray tracing");
    list->device->table->rays->cmd_barrier(list->backend);
}
