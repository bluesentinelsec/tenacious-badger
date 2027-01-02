#include "badger/instrument_catalog.h"

#include "badger/assert.h"
#include "badger/str.h"

#include "instrument_catalog_internal.h"

#include <string.h>

size_t tb_instrument_catalog_count(void)
{
    return tb_instrument_catalog_file_count;
}

static void copy_part(char *to, const char *from, size_t length)
{
    TB_ASSERT(length < TB_INSTRUMENT_CATALOG_NAME_SIZE);
    memcpy(to, from, length);
}

tb_instrument_catalog_entry tb_instrument_catalog_at(size_t index)
{
    TB_ASSERT(index < tb_instrument_catalog_file_count);
    const tb_instrument_catalog_file *const file = &tb_instrument_catalog_files[index];
    tb_instrument_catalog_entry entry = {.text = (const char *)file->bytes, .length = file->length};
    const size_t length = tb_str_length(file->path);
    const size_t slash = tb_str_find(file->path, 0, length, "/");
    const size_t dot = tb_str_find(file->path, slash, length, ".json");
    TB_ASSERT(slash < dot && dot < length);
    copy_part(entry.family, file->path, slash);
    copy_part(entry.name, file->path + slash + 1, dot - slash - 1);
    return entry;
}

bool tb_instrument_catalog_find(const char *name, size_t *index)
{
    TB_ASSERT(name != NULL);
    for (size_t at = 0; at < tb_instrument_catalog_file_count; at++)
    {
        const tb_instrument_catalog_entry entry = tb_instrument_catalog_at(at);
        if (tb_str_equal(entry.name, name))
        {
            if (index != NULL)
            {
                *index = at;
            }
            return true;
        }
    }
    return false;
}

tb_instrument_result tb_instrument_catalog_load(const tb_instrument_types *types, const char *name,
                                                const tb_allocator *allocator,
                                                tb_instrument_preset **preset)
{
    size_t index = 0;
    TB_ASSERT(types != NULL);
    TB_ASSERT(preset != NULL);
    *preset = NULL;
    if (!tb_instrument_catalog_find(name, &index))
    {
        return TB_INSTRUMENT_NOT_FOUND;
    }
    const tb_instrument_catalog_entry entry = tb_instrument_catalog_at(index);
    return tb_instrument_preset_load(types, entry.text, entry.length, allocator, preset, NULL);
}
