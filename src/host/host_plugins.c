/* The scenes a host runs: the program's entries and its native plugins
 * (host_plugins.h). */
#include "host_plugins.h"

#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/str.h"

#include <stdint.h>

/* Whether `name` is a lower-case word: a letter, then letters, digits and
 * underscores, as a demo's name is. */
static bool tb_host_plugin_name_is_a_word(const char *name)
{
    if (name[0] < 'a' || name[0] > 'z')
    {
        return false;
    }
    for (size_t at = 1; name[at] != '\0'; at++)
    {
        const char letter = name[at];
        const bool lower = letter >= 'a' && letter <= 'z';
        const bool digit = letter >= '0' && letter <= '9';
        if (!lower && !digit && letter != '_')
        {
            return false;
        }
    }
    return true;
}

/* Whether a plugin may run in this host: built for this ABI, with every
 * required field, and a word for a name. Says why not in `error`. */
static bool tb_host_plugin_check(const tb_host_plugin *plugin,
                                 char error[TB_HOST_CATALOG_ERROR_CAPACITY])
{
    if (plugin->name == NULL || !tb_host_plugin_name_is_a_word(plugin->name))
    {
        (void)tb_fmt_buffer(error, TB_HOST_CATALOG_ERROR_CAPACITY,
                            "a plugin's name must be a lower-case word: '%s'",
                            plugin->name != NULL ? plugin->name : "");
        return false;
    }
    if (plugin->abi != TB_ABI_VERSION)
    {
        (void)tb_fmt_buffer(error, TB_HOST_CATALOG_ERROR_CAPACITY,
                            "the plugin %s was built for ABI %u, and this runtime is ABI %u; "
                            "build it again with this runtime",
                            plugin->name, (unsigned)plugin->abi, (unsigned)TB_ABI_VERSION);
        return false;
    }
    const char *missing = NULL;
    if (plugin->title == NULL)
    {
        missing = "title";
    }
    else if (plugin->version == NULL)
    {
        missing = "version";
    }
    else if (plugin->scene == NULL)
    {
        missing = "scene";
    }
    if (missing != NULL)
    {
        (void)tb_fmt_buffer(error, TB_HOST_CATALOG_ERROR_CAPACITY, "the plugin %s has no %s",
                            plugin->name, missing);
        return false;
    }
    return true;
}

/* Whether one of the first `count` entries is named `name`. */
static bool tb_host_catalog_has(const tb_host_entry *entries, size_t count, const char *name)
{
    for (size_t index = 0; index < count; index++)
    {
        if (tb_str_equal(entries[index].name, name))
        {
            return true;
        }
    }
    return false;
}

bool tb_host_catalog_build(const tb_host_program *program, tb_host_catalog *catalog,
                           char error[TB_HOST_CATALOG_ERROR_CAPACITY])
{
    *catalog = (tb_host_catalog){0};
    error[0] = '\0';
    if (program->entry_count > SIZE_MAX / 4 || program->plugin_count > SIZE_MAX / 4 ||
        program->category_count > SIZE_MAX / 4)
    {
        (void)tb_fmt_buffer(error, TB_HOST_CATALOG_ERROR_CAPACITY, "too many scenes");
        return false;
    }
    const size_t entry_count = program->entry_count + program->plugin_count;
    const size_t category_count = program->category_count + (program->plugin_count > 0 ? 1u : 0u);

    /* At least one of each, so that an empty program still has arrays. */
    catalog->entries = (tb_host_entry *)tb_calloc(entry_count + 1, sizeof(*catalog->entries));
    catalog->categories =
        (const char **)tb_calloc(category_count + 1, sizeof(*catalog->categories));
    for (size_t index = 0; index < program->entry_count; index++)
    {
        catalog->entries[index] = program->entries[index];
    }
    for (size_t index = 0; index < program->category_count; index++)
    {
        catalog->categories[index] = program->categories[index];
    }
    catalog->entry_count = program->entry_count;
    catalog->category_count = program->category_count;
    for (size_t index = 0; index < program->plugin_count; index++)
    {
        const tb_host_plugin *const plugin = program->plugins[index];
        if (!tb_host_plugin_check(plugin, error))
        {
            goto refused;
        }
        if (tb_host_catalog_has(catalog->entries, catalog->entry_count, plugin->name))
        {
            (void)tb_fmt_buffer(error, TB_HOST_CATALOG_ERROR_CAPACITY,
                                "two scenes are named %s: a plugin's name must be its own",
                                plugin->name);
            goto refused;
        }
        catalog->entries[catalog->entry_count] =
            (tb_host_entry){.name = plugin->name,
                            .title = plugin->title,
                            .category = TB_HOST_PLUGIN_CATEGORY,
                            .description = plugin->description != NULL ? plugin->description : "",
                            .backends = "",
                            .scene = plugin->scene,
                            .tool = true};
        catalog->entry_count++;
    }
    if (program->plugin_count > 0)
    {
        catalog->categories[catalog->category_count] = TB_HOST_PLUGIN_CATEGORY;
        catalog->category_count++;
    }
    return true;

refused:
    tb_host_catalog_release(catalog);
    return false;
}

void tb_host_catalog_release(tb_host_catalog *catalog)
{
    tb_free(catalog->entries);
    tb_free(catalog->categories);
    *catalog = (tb_host_catalog){0};
}

const tb_host_plugin *tb_host_plugin_find(const tb_host_program *program, const char *name)
{
    for (size_t index = 0; index < program->plugin_count; index++)
    {
        const tb_host_plugin *const plugin = program->plugins[index];
        if (plugin->name != NULL && tb_str_equal(plugin->name, name))
        {
            return plugin;
        }
    }
    return NULL;
}
