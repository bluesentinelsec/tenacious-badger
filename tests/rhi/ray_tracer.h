/* A compute shader that asks a scene of two triangles which of them each of its
 * rays meets, for the tests of each backend that traces rays. */
#ifndef TB_TEST_RAY_TRACER_H
#define TB_TEST_RAY_TRACER_H

#include "badger/rhi.h"

#include <stddef.h>

/* Trace the scene on a device that has ray queries and bindless resources, with
 * trace.hlsl's MainCS as the device's backend reads it, before and after the scene
 * is updated, and check what the rays met. The device stays the caller's. */
void ray_tracer_check(tb_rhi_device *device, const void *code, size_t size);

#endif
