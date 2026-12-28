/** @file
 * @brief Acceleration structures: what the GPU traces rays through.
 *
 * A **bottom** structure holds triangles, a mesh's; a **top** one holds
 * instances of bottom ones, each with a transform, which is a scene. A shader
 * traces rays through a top one with `RayQuery`, from any stage, having found
 * it by its index as it finds every resource:
 *
 * ```hlsl
 * RaytracingAccelerationStructure Scene = ResourceDescriptorHeap[Push.Scene];
 * RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> Query;
 * Query.TraceRayInline(Scene, 0, 0xFF, Ray);
 * Query.Proceed();
 * bool Shadowed = Query.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
 * ```
 *
 * A structure is made empty, of the size its description needs, and built on
 * the GPU by a command list, from buffers:
 *
 * ```c
 * tb_rhi_ray_sizes sizes = {0};
 * tb_rhi_acceleration mesh = {0};
 * const tb_rhi_acceleration_desc desc = {.geometries = &triangles, .geometry_count = 1};
 * tb_rhi_acceleration_sizes(device, &desc, &sizes);
 * tb_rhi_acceleration_create(device, &desc, &mesh, &error);
 * // `scratch`: a buffer of TB_RHI_BUFFER_STORAGE with sizes.build_scratch bytes
 * tb_rhi_cmd_build_accelerations(list, &(tb_rhi_acceleration_build){.target = mesh,
 *     .geometries = &triangles, .geometry_count = 1, .scratch = scratch}, 1);
 * tb_rhi_cmd_acceleration_barrier(list); // before a top one is built from it, or it is traced
 * ```
 *
 * These are primitives: they keep no scene, choose no memory for scratch, and
 * wait for nothing. A renderer builds a scene's structures itself.
 *
 * **Where they are.** A device with #TB_RHI_FEATURE_RAY_QUERY has them: D3D12
 * with ray tracing tier 1.1, Vulkan with its acceleration structures and ray
 * queries, Metal on an Apple GPU with macOS 14, and the null backend, which builds
 * nothing. On every other device making one is #TB_RHI_UNAVAILABLE, and the other calls
 * are contract violations.
 *
 * **What a recreated device keeps.** tb_rhi_device_recreate() and
 * tb_rhi_device_recover() keep a structure's handle and index, and leave it
 * empty, to be built again.
 *
 * @par Threading
 * Thread-safe, but for the commands, which are externally synchronized with
 * their list.
 */
#ifndef TB_RHI_RAYS_H
#define TB_RHI_RAYS_H

#include "badger/rhi.h"

/** @brief An acceleration structure, a handle. Zero names none. */
typedef struct tb_rhi_acceleration
{
    uint32_t index;      /**< The slot of the object; private. */
    uint32_t generation; /**< Which object of the slot; private. Zero names none. */
} tb_rhi_acceleration;

/** @brief The most bytes an instance takes in a buffer of them. How many it does take is
 * the backend's own, so what tb_rhi_ray_instances_write() is given at once is what a build
 * reads: instances written apart are not one after another. */
#define TB_RHI_RAY_INSTANCE_BYTES 72u
/** @brief Alignment of an instance buffer's offset. */
#define TB_RHI_RAY_INSTANCE_ALIGNMENT 16u
/** @brief Alignment of a scratch buffer's offset. */
#define TB_RHI_RAY_SCRATCH_ALIGNMENT 256u
/** @brief The largest tb_rhi_ray_instance::id: 24 bits. */
#define TB_RHI_RAY_MAX_ID 0xFFFFFFu
/** @brief Geometries one bottom structure may have. */
#define TB_RHI_RAY_MAX_GEOMETRIES 16u

/** @brief Triangles of a bottom structure. */
typedef struct tb_rhi_ray_geometry
{
    /** Positions, three floats at the start of each vertex, in
     * #TB_RHI_STATE_GEOMETRY or #TB_RHI_STATE_SHADER_READ when built. */
    tb_rhi_buffer vertices;
    uint64_t vertex_offset; /**< Bytes to the first; a multiple of 4. */
    uint32_t vertex_stride; /**< Bytes from one to the next; a multiple of 4. */
    uint32_t vertex_count;  /**< More than the largest index. */
    tb_rhi_buffer indices;  /**< Three to a triangle, in a state as `vertices`. */
    uint64_t index_offset;  /**< Bytes to the first; a multiple of an index. */
    uint32_t index_count;   /**< A multiple of 3. */
    /** #TB_RHI_FORMAT_R16_UINT or #TB_RHI_FORMAT_R32_UINT. */
    tb_rhi_format index_format;
    /** A ray is never asked whether it hits these: the fastest. Unset, a
     * query stops at each as a candidate, as a surface with holes needs. */
    bool opaque;
} tb_rhi_ray_geometry;

/** @brief How a structure is used, as bits. */
typedef enum tb_rhi_acceleration_flag
{
    /** Built again nearly every frame, so built fast; else traced fast. */
    TB_RHI_ACCELERATION_DYNAMIC = 1u << 0,
    /** May be updated: tb_rhi_acceleration_build::update. */
    TB_RHI_ACCELERATION_UPDATABLE = 1u << 1
} tb_rhi_acceleration_flag;

/** @brief A structure to make: a top one with `max_instances`, else a bottom
 * one of `geometries`. */
typedef struct tb_rhi_acceleration_desc
{
    /** A bottom structure's: only the counts, the strides, the index format
     * and `opaque` are read, not the buffers. Borrowed for the call. */
    const tb_rhi_ray_geometry *geometries;
    uint32_t geometry_count; /**< Up to #TB_RHI_RAY_MAX_GEOMETRIES. */
    uint32_t max_instances;  /**< A top structure's; 0 makes a bottom one. */
    uint32_t flags;          /**< Bits of #tb_rhi_acceleration_flag. */
    const char *name;        /**< For debuggers; may be NULL; copied. */
} tb_rhi_acceleration_desc;

/** @brief The memory a structure takes. */
typedef struct tb_rhi_ray_sizes
{
    uint64_t bytes;          /**< The structure's own. */
    uint64_t build_scratch;  /**< Of scratch, to build it. */
    uint64_t update_scratch; /**< Of scratch, to update it; 0 without
                                #TB_RHI_ACCELERATION_UPDATABLE. */
} tb_rhi_ray_sizes;

/** @brief A bottom structure placed in a top one. */
typedef struct tb_rhi_ray_instance
{
    tb_rhi_acceleration bottom; /**< Alive for as long as the top one is traced. */
    /** From the mesh to the world: three rows of four, a row's last its
     * translation. */
    float transform[3][4];
    uint32_t id;  /**< What `InstanceID()` gives; up to #TB_RHI_RAY_MAX_ID. */
    uint8_t mask; /**< A ray meets it where this and the ray's share a bit. */
    /** Hit from both sides, whatever a ray's flags say of culling. */
    bool two_sided;
    /** Front faces are wound counter-clockwise, as the engine's meshes are, seen from
     * where the ray starts in right-handed coordinates, as the engine's are; else
     * clockwise. The transform does not change which side is the front. */
    bool counter_clockwise;
    /** A query stops at each of its triangles as a candidate, even of an
     * opaque geometry: one mesh is then placed both whole and with holes. */
    bool cut_out;
} tb_rhi_ray_instance;

/** @brief A structure to build on the GPU. */
typedef struct tb_rhi_acceleration_build
{
    tb_rhi_acceleration target; /**< What is built. */
    /** A bottom structure's, of the counts it was made with or fewer.
     * Borrowed for the call. */
    const tb_rhi_ray_geometry *geometries;
    uint32_t geometry_count; /**< As made. */
    /** A top structure's, written by tb_rhi_ray_instances_write(): of upload
     * memory, or in #TB_RHI_STATE_SHADER_READ. */
    tb_rhi_buffer instances;
    uint64_t instance_offset; /**< Bytes; a multiple of #TB_RHI_RAY_INSTANCE_ALIGNMENT. */
    /** At least 1, and up to the most it was made for. A scene of nothing is
     * one instance of a mask of 0, which no ray meets: not every device
     * survives the build of none. */
    uint32_t instance_count;
    /** GPU memory of #TB_RHI_BUFFER_STORAGE in #TB_RHI_STATE_STORAGE. Builds
     * with no barrier between them take parts of it that do not overlap. */
    tb_rhi_buffer scratch;
    uint64_t scratch_offset; /**< Bytes; a multiple of #TB_RHI_RAY_SCRATCH_ALIGNMENT. */
    /** Move what was built last to where its vertices, or instances, are now,
     * which is faster than building. The counts and indices are the same. */
    bool update;
} tb_rhi_acceleration_build;

/**
 * @brief How much memory a structure takes.
 * @param device Required non-null, with #TB_RHI_FEATURE_RAY_QUERY.
 * @param desc Required non-null.
 * @param sizes Required non-null; filled.
 * @par Threading Thread-safe.
 */
TB_API void tb_rhi_acceleration_sizes(tb_rhi_device *device, const tb_rhi_acceleration_desc *desc,
                                      tb_rhi_ray_sizes *sizes);

/**
 * @brief Make a structure, empty until it is built.
 * @param device Required non-null.
 * @param desc Required non-null; borrowed for the call.
 * @param acceleration Required non-null; set to the structure, the caller's to destroy with
 * tb_rhi_acceleration_destroy(), or to none on failure.
 * @param error May be NULL; on failure, says why.
 * @return #TB_RHI_OK; #TB_RHI_UNAVAILABLE on a device without #TB_RHI_FEATURE_RAY_QUERY;
 * #TB_RHI_OUT_OF_MEMORY where memory or bindless indices ran out; #TB_RHI_DEVICE_LOST; or
 * #TB_RHI_SYSTEM_ERROR where the graphics API refused.
 * @par Threading Thread-safe.
 */
TB_API tb_rhi_result tb_rhi_acceleration_create(tb_rhi_device *device,
                                                const tb_rhi_acceleration_desc *desc,
                                                tb_rhi_acceleration *acceleration,
                                                tb_rhi_error *error);

/**
 * @brief Destroy a structure, once the GPU has finished with it; a top one before the bottom ones
 * it holds. A none structure is ignored.
 * @param device Required non-null.
 * @param acceleration A live structure of the device, or none.
 * @par Threading Thread-safe.
 */
TB_API void tb_rhi_acceleration_destroy(tb_rhi_device *device, tb_rhi_acceleration acceleration);

/**
 * @brief The index by which shaders find a top structure.
 * @param device Required non-null.
 * @param acceleration A live structure of the device; not none.
 * @return The index; #TB_RHI_NO_INDEX for a bottom one.
 * @par Threading Thread-safe.
 */
TB_API uint32_t tb_rhi_acceleration_index(tb_rhi_device *device, tb_rhi_acceleration acceleration);

/**
 * @brief Write instances to a buffer, as the GPU reads them.
 * @param device Required non-null, with #TB_RHI_FEATURE_RAY_QUERY.
 * @param buffer A live buffer of #TB_RHI_MEMORY_UPLOAD.
 * @param offset Bytes to the first; a multiple of #TB_RHI_RAY_INSTANCE_ALIGNMENT. All
 * `count` times #TB_RHI_RAY_INSTANCE_BYTES bytes from there are the buffer's.
 * @param instances `count` of them, copied; NULL only with no count.
 * @param count How many.
 * @par Threading Thread-safe; the GPU must not be reading those bytes.
 */
TB_API void tb_rhi_ray_instances_write(tb_rhi_device *device, tb_rhi_buffer buffer, uint64_t offset,
                                       const tb_rhi_ray_instance *instances, size_t count);

/**
 * @brief Build structures on the GPU, in any order and at once.
 *
 * What a build reads, and the scratch it writes, are in the states their
 * fields name. A top structure is built after a barrier
 * (tb_rhi_cmd_acceleration_barrier()) from the bottom ones it holds.
 * @param list Required non-null, outside a pass, of a device with #TB_RHI_FEATURE_RAY_QUERY.
 * @param builds `count` of them; borrowed for the call.
 * @param count How many; may be 0.
 * @par Threading Externally synchronized with the list.
 */
TB_API void tb_rhi_cmd_build_accelerations(tb_rhi_command_list *list,
                                           const tb_rhi_acceleration_build *builds, size_t count);

/**
 * @brief Have what comes after wait for every build before, and see it.
 * @param list Required non-null, outside a pass, of a device with #TB_RHI_FEATURE_RAY_QUERY.
 * @par Threading Externally synchronized with the list.
 */
TB_API void tb_rhi_cmd_acceleration_barrier(tb_rhi_command_list *list);

#endif
