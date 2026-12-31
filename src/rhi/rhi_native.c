/* The graphics API's own objects behind the RHI's handles, looked up as
 * every other call looks handles up. */
#include "badger/rhi_native.h"

#include "rhi_internal.h"

#include "badger/assert.h"

bool tb_rhi_native_device_of(tb_rhi_device *device, tb_rhi_native_device *native)
{
    TB_ASSERT(device != NULL && native != NULL);
    *native = TB_LITERAL(tb_rhi_native_device){0};
    if (device->table->native == NULL)
    {
        return false;
    }
    device->table->native->device(device->state, native);
    return true;
}

void *tb_rhi_native_texture(tb_rhi_device *device, tb_rhi_texture texture)
{
    TB_ASSERT(device != NULL);
    const tb_rhi_slot *const slot =
        tb_rhi_slot_of(device, TB_RHI_KIND_TEXTURE, texture.index, texture.generation);

    return device->table->native == NULL ? NULL : device->table->native->texture(slot->object);
}

uint32_t tb_rhi_native_state(tb_rhi_device *device, tb_rhi_state state)
{
    TB_ASSERT(device != NULL);
    return device->table->native == NULL ? 0u : device->table->native->state(state);
}

void *tb_rhi_cmd_begin_native(tb_rhi_command_list *list)
{
    TB_ASSERT(list != NULL);
    TB_ASSERT_MSG(!list->in_pass, "the graphics API's own commands inside a pass");
    if (list->device->table->native == NULL)
    {
        return NULL;
    }
    return list->device->table->native->list_begin(list->backend);
}

void tb_rhi_cmd_end_native(tb_rhi_command_list *list)
{
    TB_ASSERT(list != NULL);
    TB_ASSERT_MSG(list->device->table->native != NULL, "native commands ended that never began");
    list->device->table->native->list_end(list->backend);
    list->has_pipeline = false;
}

bool tb_rhi_device_hook_swap_chains(tb_rhi_device *device, const tb_rhi_swap_chain_hook *hook)
{
    TB_ASSERT(device != NULL);
    TB_ASSERT(hook == NULL || (hook->attach != NULL && hook->detach != NULL));
    if (device->table->native == NULL || device->table->native->hook_swap_chains == NULL)
    {
        return false;
    }
    device->table->native->hook_swap_chains(device->state, hook);
    return true;
}
