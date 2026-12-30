/* What the RHI's cases draw with on any backend: a device with validation, the test
 * shaders (tests/data/rhi) in its language, and a target to read back. */
#ifndef TB_TEST_RHI_RIG_H
#define TB_TEST_RHI_RIG_H

#include "badger/d3dcompiler.h"
#include "badger/log.h"
#include "badger/rhi.h"

#include <stdbool.h>
#include <stdint.h>

/* Bytes from a row of a target to the next, read back: the least that every backend
 * takes. */
#define RIG_PITCH 256u

typedef struct rig
{
    tb_rhi_device *device;
    tb_rhi_device_info info;
    tb_log *log;                 /* what validation and the backend say */
    tb_d3dcompiler *d3dcompiler; /* Direct3D 11's alone */
} rig;

/* A device: WARP for Direct3D, the system's GPU on the CPU, so that every Windows machine
 * and runner draws the same pixels, and the machine's GPU for the rest. A skipped case
 * where this platform has no such backend, or this machine nothing that it runs on. */
void rig_open(rig *opened, tb_rhi_backend backend);
void rig_close(rig *opened);

/* Compile an entry point of a shader of tests/data/rhi for the device, and make it. The
 * entry is MainVS, MainPS or MainCS, by its stage. Direct3D 12's come compiled
 * (tools/make_rhi_test_shaders.py), since a machine may lack DXC. */
tb_rhi_shader rig_shader(const rig *opened, const char *name, tb_rhi_stage stage);

/* A target of RGBA8 that a case draws into, and a buffer to read it back. */
typedef struct rig_target
{
    tb_rhi_texture texture;
    tb_rhi_buffer readback;
} rig_target;

rig_target rig_target_make(const rig *opened, uint32_t width, uint32_t height);
void rig_target_free(const rig *opened, const rig_target *target);

/* Begin a pass that clears a new target. */
void rig_target_begin(tb_rhi_command_list *list, const rig_target *target, const float clear[4]);
/* Record the copy of a target, out of its pass, to its buffer. */
void rig_target_copy_back(tb_rhi_command_list *list, const rig_target *target);
/* A pixel as it was read back, red in the lowest byte. */
uint32_t rig_target_pixel(const rig *opened, const rig_target *target, uint32_t x, uint32_t y);

/* Whether each channel of two pixels is within one level of the other's: GPUs round a
 * clear's halves either way. */
bool rig_near_pixel(uint32_t a, uint32_t b);

tb_rhi_buffer rig_buffer(const rig *opened, uint64_t size, uint32_t usage, tb_rhi_memory memory);

/* Run one list, and wait until the GPU is done with it. */
void rig_run(const rig *opened, tb_rhi_command_list *list);

#endif
