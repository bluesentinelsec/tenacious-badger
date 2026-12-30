/* The D3D11 backend's timestamps. D3D11 writes the GPU's clock to a query, and
 * not to a buffer, and says what the clock ticks at, and whether it was
 * disturbed, only of a stretch of commands between the two ends of another.
 * Each submission that has timestamps is such a stretch, and what a query
 * holds is moved to the buffer it was asked for when the CPU reads it. */
#include "d3d11_internal.h"

#include "badger/memory.h"

/* What a query of a submission the GPU has finished holds: false where the
 * device was lost with it. */
static bool tb_d3d11_query_data(tb_d3d11_device *device, ID3D11Query *query, void *data, UINT size)
{
    HRESULT result = S_FALSE;

    while (result == S_FALSE)
    {
        result = ID3D11DeviceContext_GetData(device->context, (ID3D11Asynchronous *)query, data,
                                             size, 0);
        if (result == S_FALSE)
        {
            tb_thread_yield();
        }
    }
    return result == S_OK;
}

static ID3D11Query *tb_d3d11_query(tb_d3d11_device *device, D3D11_QUERY kind)
{
    const D3D11_QUERY_DESC desc = {kind, 0};
    ID3D11Query *query = NULL;

    return SUCCEEDED(ID3D11Device_CreateQuery(device->device, &desc, &query)) ? query : NULL;
}

uint64_t tb_d3d11_clock(tb_d3d11_device *device)
{
    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT data = {0};
    ID3D11Query *const query = tb_d3d11_query(device, D3D11_QUERY_TIMESTAMP_DISJOINT);

    if (query == NULL)
    {
        return 0; /* coverage-off: every device has the query */ /* coverage-on */
    }
    ID3D11DeviceContext_Begin(device->context, (ID3D11Asynchronous *)query);
    ID3D11DeviceContext_End(device->context, (ID3D11Asynchronous *)query);
    if (tb_d3d11_query_data(device, query, &data, sizeof(data)))
    {
        device->clock = data.Frequency;
    }
    (void)ID3D11Query_Release(query);
    return device->clock;
}

ID3D11Query *tb_d3d11_begin_stretch(tb_d3d11_device *device)
{
    ID3D11Query *const stretch = tb_d3d11_query(device, D3D11_QUERY_TIMESTAMP_DISJOINT);

    if (stretch != NULL)
    {
        ID3D11DeviceContext_Begin(device->context, (ID3D11Asynchronous *)stretch);
    }
    return stretch;
}

void tb_d3d11_end_stretch(tb_d3d11_device *device, ID3D11Query *stretch)
{
    if (stretch != NULL)
    {
        ID3D11DeviceContext_End(device->context, (ID3D11Asynchronous *)stretch);
        /* Its timestamps keep it. */
        (void)ID3D11Query_Release(stretch);
    }
}

void tb_d3d11_stamp(tb_d3d11_device *device, tb_d3d11_buffer *buffer, uint64_t offset,
                    uint64_t submission, ID3D11Query *stretch)
{
    tb_d3d11_timestamp stamp = {
        .stretch = stretch, .buffer = buffer, .offset = offset, .submission = submission};

    if (device->idle_query_count > 0)
    {
        device->idle_query_count--;
        stamp.query = device->idle_queries[device->idle_query_count];
    }
    else
    {
        stamp.query = tb_d3d11_query(device, D3D11_QUERY_TIMESTAMP);
    }
    if (stretch == NULL || stamp.query == NULL)
    {
        return; /* coverage-off: a query is made unless the device is lost */ /* coverage-on */
    }
    (void)ID3D11Query_AddRef(stretch);
    ID3D11DeviceContext_End(device->context, (ID3D11Asynchronous *)stamp.query);
    if (device->stamp_count == device->stamp_capacity)
    {
        device->stamp_capacity = device->stamp_capacity == 0 ? 64 : device->stamp_capacity * 2;
        device->stamps = (tb_d3d11_timestamp *)tb_realloc_array(
            device->stamps, device->stamp_capacity, sizeof(*device->stamps));
    }
    device->stamps[device->stamp_count] = stamp;
    device->stamp_count++;
}

/* A timestamp in ticks of the clock the device was described by. */
static uint64_t tb_d3d11_ticks(tb_d3d11_device *device, const tb_d3d11_timestamp *stamp)
{
    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT stretch = {0};
    UINT64 ticks = 0;

    /* Nothing is known of a time the clock was disturbed in, as by a change of
     * the GPU's power: it is given the last known, and so took no time. */
    if (tb_d3d11_query_data(device, stamp->stretch, &stretch, sizeof(stretch)) &&
        tb_d3d11_query_data(device, stamp->query, &ticks, sizeof(ticks)) && !stretch.Disjoint &&
        stretch.Frequency != 0)
    {
        device->last_tick = ticks / stretch.Frequency * device->clock +
                            ticks % stretch.Frequency * device->clock / stretch.Frequency;
    }
    return device->last_tick;
}

/* Let a timestamp go, its query to be used again. */
static void tb_d3d11_stamp_done(tb_d3d11_device *device, const tb_d3d11_timestamp *stamp)
{
    (void)ID3D11Query_Release(stamp->stretch);
    if (device->idle_query_count == device->idle_query_capacity)
    {
        device->idle_query_capacity =
            device->idle_query_capacity == 0 ? 64 : device->idle_query_capacity * 2;
        device->idle_queries = (ID3D11Query **)tb_realloc_array(
            device->idle_queries, device->idle_query_capacity, sizeof(*device->idle_queries));
    }
    device->idle_queries[device->idle_query_count] = stamp->query;
    device->idle_query_count++;
}

void tb_d3d11_resolve_stamps(tb_d3d11_device *device, const tb_d3d11_buffer *buffer,
                             uint64_t completed, bool read)
{
    size_t kept = 0;

    for (size_t index = 0; index < device->stamp_count; index++)
    {
        const tb_d3d11_timestamp stamp = device->stamps[index];
        if (stamp.buffer != buffer || (read && stamp.submission > completed))
        {
            device->stamps[kept] = stamp;
            kept++;
            continue;
        }
        if (read)
        {
            const uint64_t ticks = tb_d3d11_ticks(device, &stamp);
            memcpy(stamp.buffer->cpu + stamp.offset, &ticks, sizeof(ticks));
        }
        tb_d3d11_stamp_done(device, &stamp);
    }
    device->stamp_count = kept;
}

void tb_d3d11_release_stamps(tb_d3d11_device *device)
{
    for (size_t index = 0; index < device->stamp_count; index++)
    {
        /* coverage-off: a buffer is destroyed, and its timestamps with it, before its device */
        tb_d3d11_stamp_done(device, &device->stamps[index]);
        /* coverage-on */
    }
    for (size_t index = 0; index < device->idle_query_count; index++)
    {
        (void)ID3D11Query_Release(device->idle_queries[index]);
    }
    tb_free(device->stamps);
    tb_free(device->idle_queries);
}
