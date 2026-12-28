/* A compute shader that asks a scene of two triangles which of them each of its
 * rays meets, for the tests of each backend that traces rays. */
#ifndef TB_TEST_RAY_TRACER_H
#define TB_TEST_RAY_TRACER_H

#include "badger/rhi.h"
#include "badger/shader.h"

#include <stddef.h>

/* Trace the scene on a device that has ray queries and bindless resources, with
 * trace.hlsl's MainCS as the device's backend reads it, before and after the scene
 * is updated, and check what the rays met. The device stays the caller's. */
void ray_tracer_check(tb_rhi_device *device, const void *code, size_t size);

/* The same on a backend's own device, with trace.hlsl compiled for `target`, and that
 * validation finds nothing to say; skipped where there is no such device. */
void ray_tracer_check_backend(tb_rhi_backend backend, tb_shader_target target);

#endif
