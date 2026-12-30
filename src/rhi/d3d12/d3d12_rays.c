/* The D3D12 backend's acceleration structures, by DXR 1.1. Each is a buffer
 * in the one state D3D12 gives them, which never changes: builds and what
 * reads them are ordered by barriers of unordered access. */
#include "d3d12_internal.h"

#include "badger/assert.h"
#include "badger/memory.h"

#include <string.h>

TB_STATIC_ASSERT(sizeof(D3D12_RAYTRACING_INSTANCE_DESC) <= TB_RHI_RAY_INSTANCE_BYTES,
                 "an instance as D3D12 reads it");
TB_STATIC_ASSERT(D3D12_RAYTRACING_INSTANCE_DESCS_BYTE_ALIGNMENT == TB_RHI_RAY_INSTANCE_ALIGNMENT,
                 "the alignment of instances");
TB_STATIC_ASSERT(D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BYTE_ALIGNMENT ==
                     TB_RHI_RAY_SCRATCH_ALIGNMENT,
                 "the alignment of scratch");

typedef struct tb_d3d12_acceleration
{
    ID3D12Resource *resource;
    D3D12_GPU_VIRTUAL_ADDRESS address;
} tb_d3d12_acceleration;

/* Where a buffer is on the GPU; 0 for none, as when a size is asked. */
static D3D12_GPU_VIRTUAL_ADDRESS tb_d3d12_address_of(const void *object)
{
    const tb_d3d12_buffer *const buffer = (const tb_d3d12_buffer *)object;

    return buffer == NULL ? 0 : ID3D12Resource_GetGPUVirtualAddress(buffer->resource);
}

static void tb_d3d12_ray_triangles(const tb_rhi_ray_geometry_ref *ref,
                                   D3D12_RAYTRACING_GEOMETRY_DESC *desc)
{
    const tb_rhi_ray_geometry *const from = ref->geometry;
    D3D12_RAYTRACING_GEOMETRY_TRIANGLES_DESC *const to = &desc->Triangles;

    desc->Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
    desc->Flags =
        from->opaque ? D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE : D3D12_RAYTRACING_GEOMETRY_FLAG_NONE;
    to->IndexFormat = tb_dxgi_format(from->index_format);
    to->IndexCount = from->index_count;
    to->IndexBuffer = tb_d3d12_address_of(ref->indices) + from->index_offset;
    to->VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT;
    to->VertexCount = from->vertex_count;
    to->VertexBuffer.StartAddress = tb_d3d12_address_of(ref->vertices) + from->vertex_offset;
    to->VertexBuffer.StrideInBytes = from->vertex_stride;
}

/* What D3D12 builds, or is asked the size of. It points into `geometries`,
 * which outlives it. */
static D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS tb_d3d12_ray_inputs(
    const tb_rhi_acceleration_ref *ref, D3D12_RAYTRACING_GEOMETRY_DESC *geometries)
{
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs = TB_ZERO;

    inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
    inputs.Flags = (ref->flags & TB_RHI_ACCELERATION_DYNAMIC) != 0
                       ? D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_BUILD
                       : D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
    if ((ref->flags & TB_RHI_ACCELERATION_UPDATABLE) != 0)
    {
        inputs.Flags |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_UPDATE;
    }
    if (ref->top)
    {
        inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
        inputs.NumDescs = ref->instance_count;
        inputs.InstanceDescs = tb_d3d12_address_of(ref->instances) + ref->instance_offset;
        return inputs;
    }
    for (uint32_t index = 0; index < ref->geometry_count; index++)
    {
        tb_d3d12_ray_triangles(&ref->geometries[index], &geometries[index]);
    }
    inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
    inputs.NumDescs = ref->geometry_count;
    inputs.pGeometryDescs = geometries;
    return inputs;
}

static void tb_d3d12_acceleration_sizes(void *state, const tb_rhi_acceleration_ref *ref,
                                        tb_rhi_ray_sizes *sizes)
{
    const tb_d3d12_device *const device = (const tb_d3d12_device *)state;
    D3D12_RAYTRACING_GEOMETRY_DESC geometries[TB_RHI_RAY_MAX_GEOMETRIES] = TB_ZERO;
    const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs =
        tb_d3d12_ray_inputs(ref, geometries);
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info = {0};

    ID3D12Device5_GetRaytracingAccelerationStructurePrebuildInfo(device->rays, &inputs, &info);
    sizes->bytes = info.ResultDataMaxSizeInBytes;
    sizes->build_scratch = info.ScratchDataSizeInBytes;
    sizes->update_scratch =
        (ref->flags & TB_RHI_ACCELERATION_UPDATABLE) != 0 ? info.UpdateScratchDataSizeInBytes : 0;
}

static tb_rhi_result tb_d3d12_acceleration_create(void *state, const tb_rhi_acceleration_kept *kept,
                                                  const char *name, tb_rhi_indices indices,
                                                  void **object, tb_rhi_error *error)
{
    tb_d3d12_device *const device = (tb_d3d12_device *)state;
    const D3D12_HEAP_PROPERTIES heap = {D3D12_HEAP_TYPE_DEFAULT, (D3D12_CPU_PAGE_PROPERTY)0,
                                        (D3D12_MEMORY_POOL)0, 0, 0};
    D3D12_RESOURCE_DESC resource = TB_ZERO;
    tb_d3d12_acceleration *made = NULL;
    HRESULT result = S_OK;

    resource.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    resource.Width = kept->bytes;
    resource.Height = 1;
    resource.DepthOrArraySize = 1;
    resource.MipLevels = 1;
    resource.SampleDesc.Count = 1;
    resource.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    resource.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    made = (tb_d3d12_acceleration *)tb_calloc(1, sizeof(*made));
    result = ID3D12Device_CreateCommittedResource(
        device->device, &heap, D3D12_HEAP_FLAG_NONE, &resource,
        D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE, NULL, TB_COM_ID(IID_ID3D12Resource),
        (void **)&made->resource);
    if (FAILED(result))
    {
        tb_free(made);
        return tb_d3d12_fail(error, result, "an acceleration structure");
    }
    made->address = ID3D12Resource_GetGPUVirtualAddress(made->resource);
    tb_d3d12_name((ID3D12Object *)made->resource, name);
    if (indices.read != TB_RHI_NO_INDEX)
    {
        D3D12_SHADER_RESOURCE_VIEW_DESC view = TB_ZERO;
        view.Format = DXGI_FORMAT_UNKNOWN;
        view.ViewDimension = D3D12_SRV_DIMENSION_RAYTRACING_ACCELERATION_STRUCTURE;
        view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        view.RaytracingAccelerationStructure.Location = made->address;
        /* The view names an address, and so no resource. */
        ID3D12Device_CreateShaderResourceView(
            device->device, NULL, &view,
            tb_d3d12_descriptor(device->resources_cpu, device->resource_increment, indices.read));
    }
    *object = made;
    return TB_RHI_OK;
}

static void tb_d3d12_acceleration_destroy(void *state, void *object)
{
    tb_d3d12_acceleration *const acceleration = (tb_d3d12_acceleration *)object;

    (void)state;
    (void)ID3D12Resource_Release(acceleration->resource);
    tb_free(acceleration);
}

static void tb_d3d12_ray_instance(void *state, const tb_rhi_ray_instance *instance,
                                  const void *bottom, uint8_t *bytes)
{
    D3D12_RAYTRACING_INSTANCE_DESC desc = {0};

    (void)state;
    memcpy(desc.Transform, instance->transform, sizeof(desc.Transform));
    desc.InstanceID = instance->id & TB_RHI_RAY_MAX_ID;
    desc.InstanceMask = instance->mask;
    if (instance->two_sided)
    {
        desc.Flags |= D3D12_RAYTRACING_INSTANCE_FLAG_TRIANGLE_CULL_DISABLE;
    }
    if (instance->cut_out)
    {
        desc.Flags |= D3D12_RAYTRACING_INSTANCE_FLAG_FORCE_NON_OPAQUE;
    }
    /* The API sees a triangle in left-handed coordinates, where it is wound the other way. */
    if (!instance->counter_clockwise)
    {
        desc.Flags |= D3D12_RAYTRACING_INSTANCE_FLAG_TRIANGLE_FRONT_COUNTERCLOCKWISE;
    }
    desc.AccelerationStructure = ((const tb_d3d12_acceleration *)bottom)->address;
    memcpy(bytes, &desc, sizeof(desc));
}

static void tb_d3d12_cmd_build(void *list, const tb_rhi_acceleration_ref *ref, void *target,
                               void *scratch, uint64_t scratch_offset, bool update)
{
    const tb_d3d12_list *const d3d12_list = (const tb_d3d12_list *)list;
    const tb_d3d12_acceleration *const acceleration = (const tb_d3d12_acceleration *)target;
    D3D12_RAYTRACING_GEOMETRY_DESC geometries[TB_RHI_RAY_MAX_GEOMETRIES] = TB_ZERO;
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC build = {0};

    build.Inputs = tb_d3d12_ray_inputs(ref, geometries);
    build.DestAccelerationStructureData = acceleration->address;
    build.ScratchAccelerationStructureData = tb_d3d12_address_of(scratch) + scratch_offset;
    if (update)
    {
        build.Inputs.Flags |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PERFORM_UPDATE;
        build.SourceAccelerationStructureData = acceleration->address;
    }
    ID3D12GraphicsCommandList4_BuildRaytracingAccelerationStructure(d3d12_list->rays, &build, 0,
                                                                    NULL);
}

static void tb_d3d12_cmd_ray_barrier(void *list)
{
    const tb_d3d12_list *const d3d12_list = (const tb_d3d12_list *)list;
    D3D12_RESOURCE_BARRIER barrier = TB_ZERO;

    /* Of no one resource: every write before is over, scratch's too. */
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    ID3D12GraphicsCommandList_ResourceBarrier(d3d12_list->list, 1, &barrier);
}

const tb_rhi_ray_table tb_d3d12_rays = {.instance_bytes = sizeof(D3D12_RAYTRACING_INSTANCE_DESC),
                                        .sizes = tb_d3d12_acceleration_sizes,
                                        .create = tb_d3d12_acceleration_create,
                                        .destroy = tb_d3d12_acceleration_destroy,
                                        .instance = tb_d3d12_ray_instance,
                                        .cmd_build = tb_d3d12_cmd_build,
                                        .cmd_barrier = tb_d3d12_cmd_ray_barrier};
