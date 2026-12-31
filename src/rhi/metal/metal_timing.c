/* The GPU's clock, by counter sample buffers.
 *
 * Apple's GPUs read their clock only where a stage of an encoder begins or ends,
 * and run encoders beside each other: one encoded later may end first. So each
 * encoder of a list samples its ends, and a timestamp is the latest of those
 * encoded before it, which is when the GPU has finished them all. They are read
 * once the list is done, on the CPU.
 *
 * An encoder that runs nothing writes no sample. What is then read is zero, or
 * what an earlier list left there, and that is earlier than anything of this list.
 *
 * A process may have only some thirty sample buffers, so a device has a few, and
 * lists take parts of them. A list that finds no part free goes on without:
 * its timestamps then say no more than its samples do. */
#include "badger/assert.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "metal_internal.h"

#include <string.h>

enum
{
    TIMING_CHUNK_SAMPLES = 128, /* the part of a sample buffer a list takes at a time */
    TIMING_BUFFER_CHUNKS = 32,  /* 32 KiB a buffer, the most Metal takes */
    TIMING_CHUNKS = TB_METAL_SAMPLE_BUFFERS * TIMING_BUFFER_CHUNKS,
    TIMING_ENCODER_SAMPLES = 3 /* the most one encoder takes */
};
#define TIMING_DONT_SAMPLE (~0ul)         /* MTLCounterDontSample */
#define TIMING_ERROR_VALUE (~UINT64_C(0)) /* MTLCounterErrorValue */
#define TIMING_FAMILY_APPLE7 1007ul       /* MTLGPUFamilyApple7: the M1's */
#define TIMING_AT_STAGE_BOUNDARY 0ul      /* MTLCounterSamplingPointAtStageBoundary */
#define TIMING_NANOSECONDS UINT64_C(1000000000)

TB_STATIC_ASSERT(TIMING_CHUNKS == 64, "a bit of sample_chunks for each chunk");

typedef struct timing_range
{
    unsigned long first, count;
} timing_range;

typedef struct timing_stamp
{
    void *dest; /* retained */
    uint64_t offset;
    size_t samples; /* how many the list had taken */
} timing_stamp;

struct tb_metal_timing
{
    uint32_t chunks[TIMING_CHUNKS];
    size_t chunk_count;
    size_t sample_count; /* the first is the first encoder's beginning, the others are ends */
    timing_stamp stamps[TB_RHI_LIST_TIMESTAMPS];
    size_t stamp_count;
};

static bool answers_yes(tb_metal_device *d, const char *method, unsigned long value)
{
    return TB_METAL_METHOD(d, bool, unsigned long)(d->gpu, d->selector(method), value);
}

/* coverage-off: only Apple's own GPUs have the clock, and CI's Macs have a virtual one */
/* The counter set that holds the clock, or NULL. */
static void *timestamp_set(tb_metal_device *d)
{
    void *const sets = tb_metal_get(d, d->gpu, "counterSets");
    const unsigned long count =
        ((unsigned long (*)(void *, void *))d->send)(sets, d->selector("count"));

    for (unsigned long i = 0; i < count; i++)
    {
        void *const set =
            TB_METAL_METHOD(d, void *, unsigned long)(sets, d->selector("objectAtIndex:"), i);
        const char *const name =
            (const char *)tb_metal_get(d, tb_metal_get(d, set, "name"), "UTF8String");
        if (name != NULL && tb_str_equal(name, "timestamp"))
        {
            return set;
        }
    }
    return NULL;
}

uint64_t tb_metal_timing_open(tb_metal_device *d)
{
    /* Only of Apple's own GPUs is a tick known to be a nanosecond. */
    if (!answers_yes(d, "supportsFamily:", TIMING_FAMILY_APPLE7) ||
        !answers_yes(d, "supportsCounterSampling:", TIMING_AT_STAGE_BOUNDARY))
    {
        return 0;
    }
    void *const set = timestamp_set(d);
    if (set == NULL)
    {
        return 0;
    }
    void *const desc = tb_metal_get(d, d->get_class("MTLCounterSampleBufferDescriptor"), "new");
    tb_metal_set(d, desc, "setCounterSet:", set);
    tb_metal_number(d, desc, "setStorageMode:", 0); /* Shared */
    tb_metal_number(d, desc, "setSampleCount:", TIMING_BUFFER_CHUNKS * TIMING_CHUNK_SAMPLES);
    for (size_t i = 0; i < TB_METAL_SAMPLE_BUFFERS; i++)
    {
        d->sample_buffers[i] = TB_METAL_METHOD(d, void *, void *, void **)(
            d->gpu, d->selector("newCounterSampleBufferWithDescriptor:error:"), desc, NULL);
        if (d->sample_buffers[i] == NULL)
        {
            break;
        }
        d->sample_chunks |= UINT64_C(0xFFFFFFFF) << (i * TIMING_BUFFER_CHUNKS);
    }
    tb_metal_release(d, desc);
    return d->sample_buffers[0] != NULL ? TIMING_NANOSECONDS : 0;
}
/* coverage-on */

void tb_metal_timing_close(tb_metal_device *d)
{
    for (size_t i = 0; i < TB_METAL_SAMPLE_BUFFERS; i++)
    {
        tb_metal_release(d, d->sample_buffers[i]);
        d->sample_buffers[i] = NULL;
    }
    d->sample_chunks = 0;
}

tb_metal_timing *tb_metal_timing_create(const tb_metal_device *d)
{
    return (tb_metal_timing *)(d->sample_buffers[0] != NULL ? tb_calloc(1, sizeof(tb_metal_timing))
                                                            : NULL);
}

/* coverage-off: only Apple's own GPUs have the clock, and CI's Macs have a virtual one */
void tb_metal_timing_destroy(tb_metal_device *d, tb_metal_timing *timing)
{
    if (timing == NULL)
    {
        return;
    }
    for (size_t i = 0; i < timing->stamp_count; i++)
    {
        tb_metal_release(d, timing->stamps[i].dest);
    }
    tb_free(timing);
}

/* Take a free chunk, or say there is none. */
static bool take_chunk(tb_metal_device *d, tb_metal_timing *timing)
{
    bool taken = false;

    tb_mutex_lock(&d->lock);
    for (uint32_t chunk = 0; chunk < TIMING_CHUNKS && !taken; chunk++)
    {
        const uint64_t bit = UINT64_C(1) << chunk;
        if ((d->sample_chunks & bit) != 0)
        {
            d->sample_chunks &= ~bit;
            timing->chunks[timing->chunk_count] = chunk;
            timing->chunk_count++;
            taken = true;
        }
    }
    tb_mutex_unlock(&d->lock);
    return taken;
}

/* Where an encoder's samples go: `count` of them, together in one sample buffer.
 * Gives the buffer and the first one's place in it, or NULL for none free. */
static void *take_samples(tb_metal_device *d, tb_metal_timing *timing, size_t count,
                          unsigned long *place)
{
    size_t within = timing->sample_count % TIMING_CHUNK_SAMPLES;

    TB_ASSERT(count <= TIMING_ENCODER_SAMPLES);
    if (within + count > TIMING_CHUNK_SAMPLES)
    {
        /* The rest of this chunk stays unwritten, and is read as an empty encoder's. */
        timing->sample_count += TIMING_CHUNK_SAMPLES - within;
        within = 0;
    }
    if (timing->sample_count == timing->chunk_count * TIMING_CHUNK_SAMPLES &&
        !take_chunk(d, timing))
    {
        return NULL;
    }
    const uint32_t chunk = timing->chunks[timing->sample_count / TIMING_CHUNK_SAMPLES];
    *place = (chunk % TIMING_BUFFER_CHUNKS) * (unsigned long)TIMING_CHUNK_SAMPLES + within;
    timing->sample_count += count;
    return d->sample_buffers[chunk / TIMING_BUFFER_CHUNKS];
}

/* The sample attachment of a pass's descriptor, given the buffer it samples to. */
static void *attach(tb_metal_device *d, void *desc, void *buffer)
{
    void *const attachment =
        TB_METAL_METHOD(d, void *, unsigned long)(tb_metal_get(d, desc, "sampleBufferAttachments"),
                                                  d->selector("objectAtIndexedSubscript:"), 0ul);
    tb_metal_set(d, attachment, "setSampleBuffer:", buffer);
    return attachment;
}

void tb_metal_timing_render(tb_metal_device *d, tb_metal_timing *timing, void *desc)
{
    if (timing == NULL)
    {
        return;
    }
    const bool first = timing->sample_count == 0;
    unsigned long place = 0;
    void *const buffer = take_samples(d, timing, first ? 3 : 2, &place);
    if (buffer == NULL)
    {
        return;
    }
    void *const attachment = attach(d, desc, buffer);
    tb_metal_number(d, attachment,
                    "setStartOfVertexSampleIndex:", first ? place : TIMING_DONT_SAMPLE);
    place += first ? 1 : 0;
    /* A pass that only clears has no fragments, and ends with its vertices. */
    tb_metal_number(d, attachment, "setEndOfVertexSampleIndex:", place);
    tb_metal_number(d, attachment, "setStartOfFragmentSampleIndex:", TIMING_DONT_SAMPLE);
    tb_metal_number(d, attachment, "setEndOfFragmentSampleIndex:", place + 1);
}

void *tb_metal_timing_encoder(tb_metal_device *d, tb_metal_timing *timing, void *commands,
                              tb_metal_encoder kind)
{
    static const struct
    {
        const char *plain;
        const char *sampled;
        const char *type;
        const char *make;
    } encoders[] = {
        TB_ENTRY(TB_METAL_ENCODER_COMPUTE,
                 {"computeCommandEncoder", "computeCommandEncoderWithDescriptor:",
                  "MTLComputePassDescriptor", "computePassDescriptor"}),
        TB_ENTRY(TB_METAL_ENCODER_BLIT, {"blitCommandEncoder", "blitCommandEncoderWithDescriptor:",
                                         "MTLBlitPassDescriptor", "blitPassDescriptor"}),
        TB_ENTRY(TB_METAL_ENCODER_ACCELERATION,
                 {"accelerationStructureCommandEncoder",
                  "accelerationStructureCommandEncoderWithDescriptor:",
                  "MTLAccelerationStructurePassDescriptor",
                  "accelerationStructurePassDescriptor"})};
    const bool first = timing != NULL && timing->sample_count == 0;
    unsigned long place = 0;
    void *const buffer = timing != NULL ? take_samples(d, timing, first ? 2 : 1, &place) : NULL;

    if (buffer == NULL)
    {
        return tb_metal_get(d, commands, encoders[kind].plain);
    }
    void *const desc = tb_metal_get(d, d->get_class(encoders[kind].type), encoders[kind].make);
    void *const attachment = attach(d, desc, buffer);
    tb_metal_number(d, attachment,
                    "setStartOfEncoderSampleIndex:", first ? place : TIMING_DONT_SAMPLE);
    tb_metal_number(d, attachment, "setEndOfEncoderSampleIndex:", place + (first ? 1 : 0));
    return TB_METAL_METHOD(d, void *, void *)(commands, d->selector(encoders[kind].sampled), desc);
}

void tb_metal_timing_stamp(tb_metal_device *d, tb_metal_timing *timing, void *dest, uint64_t offset)
{
    TB_ASSERT(timing != NULL && timing->stamp_count < TB_RHI_LIST_TIMESTAMPS);
    timing->stamps[timing->stamp_count] = TB_LITERAL(timing_stamp){
        .dest = tb_metal_get(d, dest, "retain"),
        .offset = offset,
        .samples = timing->sample_count,
    };
    timing->stamp_count++;
}

/* The later of a time and a sample, which may hold no time. */
static uint64_t later(uint64_t time, uint64_t sample)
{
    return sample != TIMING_ERROR_VALUE && sample > time ? sample : time;
}

/* The samples of a list the GPU is done with, which the caller frees. */
static uint64_t *read_samples(tb_metal_device *d, const tb_metal_timing *timing)
{
    uint64_t *const samples = (uint64_t *)tb_calloc(timing->sample_count + 1, sizeof(*samples));

    for (size_t first = 0; first < timing->sample_count; first += TIMING_CHUNK_SAMPLES)
    {
        const uint32_t chunk = timing->chunks[first / TIMING_CHUNK_SAMPLES];
        const size_t left = timing->sample_count - first;
        const timing_range range = {
            .first = (chunk % TIMING_BUFFER_CHUNKS) * (unsigned long)TIMING_CHUNK_SAMPLES,
            .count = left < TIMING_CHUNK_SAMPLES ? left : TIMING_CHUNK_SAMPLES};
        void *const data = TB_METAL_METHOD(d, void *, timing_range)(
            d->sample_buffers[chunk / TIMING_BUFFER_CHUNKS], d->selector("resolveCounterRange:"),
            range);
        if (data != NULL)
        {
            memcpy(samples + first, tb_metal_get(d, data, "bytes"), range.count * sizeof(*samples));
        }
    }
    return samples;
}

void tb_metal_timing_finish(tb_metal_device *d, tb_metal_timing *timing)
{
    void *const pool = d->pool_push();
    uint64_t *const samples = read_samples(d, timing);
    size_t read = 0;

    /* From what was finished before the list: its first encoder may have begun
     * beside the work of a list before it, whose time is not this one's. */
    for (size_t i = 0; i < timing->stamp_count; i++)
    {
        const timing_stamp *const stamp = &timing->stamps[i];
        for (; read < stamp->samples; read++)
        {
            d->last_end = later(d->last_end, samples[read]);
        }
        /* Before anything of the list ran is when its first encoder began. */
        const uint64_t value = read == 0 ? later(d->last_end, samples[0]) : d->last_end;
        uint8_t *const bytes = (uint8_t *)tb_metal_get(d, stamp->dest, "contents");
        memcpy(bytes + stamp->offset, &value, sizeof(value));
    }
    for (; read < timing->sample_count; read++)
    {
        d->last_end = later(d->last_end, samples[read]);
    }
    tb_free(samples);
    for (size_t i = 0; i < timing->chunk_count; i++)
    {
        d->sample_chunks |= UINT64_C(1) << timing->chunks[i];
    }
    tb_metal_timing_destroy(d, timing);
    d->pool_pop(pool);
}

void tb_metal_timing_discard(tb_metal_device *d, tb_metal_timing *timing)
{
    if (timing == NULL)
    {
        return;
    }
    tb_mutex_lock(&d->lock);
    for (size_t i = 0; i < timing->chunk_count; i++)
    {
        d->sample_chunks |= UINT64_C(1) << timing->chunks[i];
    }
    tb_mutex_unlock(&d->lock);
    tb_metal_timing_destroy(d, timing);
}
/* coverage-on */
