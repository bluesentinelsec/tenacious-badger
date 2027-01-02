/* Groups of parts: a `part-list` says where each begins and ends, between the
 * parts, and tells those that overlap apart by their numbers. */
#include "musicxml_internal.h"

#include "badger/assert.h"

static tb_musicxml_group_symbol tb_mx_symbol_of(tb_text name)
{
    static const char *const names[] = {"none", "brace", "line", "bracket", "square"};
    for (size_t index = 0; index < sizeof(names) / sizeof(names[0]); index++)
    {
        if (tb_text_equal(name, tb_text_from_cstr(names[index])))
        {
            return (tb_musicxml_group_symbol)index;
        }
    }
    return TB_MUSICXML_GROUP_NONE;
}

static tb_musicxml_group_barline tb_mx_barline_of(tb_text name)
{
    if (tb_text_equal(name, TB_TEXT("yes")))
    {
        return TB_MUSICXML_GROUP_BARLINE_COMMON;
    }
    return tb_text_equal(name, TB_TEXT("Mensurstrich")) ? TB_MUSICXML_GROUP_BARLINE_BETWEEN
                                                        : TB_MUSICXML_GROUP_BARLINE_APART;
}

static bool tb_mx_begins_group(const tb_xml_document *document, tb_xml_node node)
{
    return tb_text_equal(tb_mx_attribute_of(document, node, TB_TEXT("type")), TB_TEXT("start"));
}

static void tb_mx_begin_group(tb_musicxml_score *score, tb_xml_node node, size_t part)
{
    const tb_xml_document *const document = score->document;
    tb_musicxml_group *const group = &score->groups[score->group_count];
    group->name = tb_mx_child_text(document, node, TB_TEXT("group-name"));
    group->abbreviation = tb_mx_child_text(document, node, TB_TEXT("group-abbreviation"));
    group->symbol = tb_mx_symbol_of(tb_mx_child_text(document, node, TB_TEXT("group-symbol")));
    group->barline = tb_mx_barline_of(tb_mx_child_text(document, node, TB_TEXT("group-barline")));
    group->has_common_time = tb_xml_child(document, node, TB_TEXT("group-time")) != TB_XML_NO_NODE;
    group->first_part = part;
    group->part_count = score->part_count - part;
    group->node = node;
    score->group_count++;
}

/* End the group that began last of those with a number that are still open. */
static void tb_mx_end_group(tb_musicxml_score *score, bool *is_open, tb_xml_node node, size_t part)
{
    const tb_text name = TB_TEXT("number");
    const tb_text number = tb_mx_attribute_of(score->document, node, name);
    for (size_t index = score->group_count; index > 0; index--)
    {
        tb_musicxml_group *const group = &score->groups[index - 1];
        const tb_text begun = tb_mx_attribute_of(score->document, group->node, name);
        if (is_open[index - 1] && tb_text_equal(begun.length > 0 ? begun : TB_TEXT("1"),
                                                number.length > 0 ? number : TB_TEXT("1")))
        {
            group->part_count = part - group->first_part;
            is_open[index - 1] = false;
            return;
        }
    }
}

bool tb_mx_read_groups(tb_musicxml_score *score, tb_xml_node list, tb_arena *arena)
{
    const tb_xml_document *const document = score->document;
    bool *is_open = NULL;
    size_t count = 0;
    size_t part = 0;
    for (tb_xml_node node = tb_xml_child(document, list, TB_TEXT("part-group"));
         node != TB_XML_NO_NODE; node = tb_xml_next_named(document, node, TB_TEXT("part-group")))
    {
        count += tb_mx_begins_group(document, node) ? 1 : 0;
    }
    if (count == 0)
    {
        return true;
    }
    score->groups = (tb_musicxml_group *)tb_arena_try_calloc(
        arena, count, sizeof(tb_musicxml_group), TB_ALIGN_OF(tb_musicxml_group));
    is_open = (bool *)tb_arena_try_calloc(arena, count, sizeof(bool), TB_ALIGN_OF(bool));
    if (score->groups == NULL || is_open == NULL)
    {
        return false;
    }
    for (tb_xml_node node = tb_xml_child(document, list, TB_TEXT("")); node != TB_XML_NO_NODE;
         node = tb_xml_next_named(document, node, TB_TEXT("")))
    {
        if (score->elements[node] == TB_MX_E_SCORE_PART)
        {
            part++;
        }
        else if (tb_mx_begins_group(document, node))
        {
            is_open[score->group_count] = true;
            tb_mx_begin_group(score, node, part);
        }
        else
        {
            tb_mx_end_group(score, is_open, node, part);
        }
    }
    return true;
}

const tb_musicxml_group *tb_musicxml_groups(const tb_musicxml_score *score, size_t *count)
{
    TB_ASSERT(score != NULL && count != NULL);
    *count = score->group_count;
    return score->groups;
}
