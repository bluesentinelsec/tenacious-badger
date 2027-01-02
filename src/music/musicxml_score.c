/* A score: its parts, its measures and what it says of itself, each found once
 * when it is read, over the XML document that holds everything else. */
#include "musicxml_internal.h"

#include "badger/assert.h"
#include "badger/sort.h"

#include <string.h>

/* -------------------------------------------------------------------------
 * XML.
 * ------------------------------------------------------------------------- */

tb_musicxml_result tb_mx_parse(const void *bytes, size_t length, size_t max_length, tb_arena *arena,
                               const tb_xml_document **document, tb_musicxml_error *error)
{
    tb_xml_options options = TB_ZERO;
    tb_xml_error found = TB_ZERO;
    tb_musicxml_result result = TB_MUSICXML_INVALID;
    tb_musicxml_fault fault = TB_MUSICXML_FAULT_MARKUP;
    options.max_length = max_length;
    switch (tb_xml_parse(bytes, length, &options, arena, document, &found))
    {
    case TB_XML_OK:
        return TB_MUSICXML_OK;
    case TB_XML_NO_MEMORY:
        result = TB_MUSICXML_NO_MEMORY;
        fault = TB_MUSICXML_FAULT_MEMORY;
        break;
    case TB_XML_TOO_LARGE:
    case TB_XML_TOO_DEEP:
    case TB_XML_TOO_MANY_ATTRIBUTES:
        result = TB_MUSICXML_TOO_LARGE;
        fault = TB_MUSICXML_FAULT_LIMIT;
        break;
    case TB_XML_BAD_ENCODING:
        fault = TB_MUSICXML_FAULT_ENCODING;
        break;
    case TB_XML_TRUNCATED:
        fault = TB_MUSICXML_FAULT_TRUNCATED;
        break;
    case TB_XML_UNSUPPORTED:
        result = TB_MUSICXML_UNSUPPORTED;
        break;
    case TB_XML_INVALID:
    case TB_XML_MALFORMED:
    case TB_XML_OUTPUT_FAILED: /* Of writing, and never of this. */
        break;
    }
    (void)tb_mx_fail_file(error, result, fault, found.reason);
    error->offset = found.offset;
    error->line = found.line;
    error->column = found.column;
    tb_mx_copy(error->element, sizeof(error->element), tb_text_from_cstr(found.name));
    return result;
}

/* -------------------------------------------------------------------------
 * Parts and measures.
 * ------------------------------------------------------------------------- */

static size_t tb_mx_count(const tb_xml_document *document, tb_xml_node node, tb_text name)
{
    size_t count = 0;
    for (tb_xml_node child = tb_xml_child(document, node, name); child != TB_XML_NO_NODE;
         child = tb_xml_next_named(document, child, name))
    {
        count++;
    }
    return count;
}

tb_text tb_mx_attribute_of(const tb_xml_document *document, tb_xml_node node, tb_text name)
{
    tb_text value = TB_ZERO;
    (void)tb_xml_find_attribute(document, node, name, &value);
    return tb_mx_trim(value);
}

tb_text tb_mx_child_text(const tb_xml_document *document, tb_xml_node node, tb_text name)
{
    return tb_mx_trim(tb_xml_text(document, tb_xml_child(document, node, name)));
}

tb_musicxml_result tb_mx_fail_memory_of(tb_musicxml_error *error)
{
    return tb_mx_fail_file(error, TB_MUSICXML_NO_MEMORY, TB_MUSICXML_FAULT_MEMORY,
                           "there is no more memory");
}

static int tb_mx_compare_parts(const void *left, const void *right, void *context)
{
    const tb_mx_part *const parts = (const tb_mx_part *)context;
    return tb_text_compare(parts[*(const size_t *)left].shown.id,
                           parts[*(const size_t *)right].shown.id);
}

/* List the parts of the part list, in its order. */
static tb_musicxml_result tb_mx_list_parts(tb_musicxml_score *score, tb_arena *arena,
                                           tb_musicxml_error *error)
{
    const tb_text name = TB_TEXT("score-part");
    const tb_xml_document *const document = score->document;
    const tb_xml_node list = tb_xml_child(document, tb_xml_root(document), TB_TEXT("part-list"));
    size_t index = 0;
    score->part_count = tb_mx_count(document, list, name);
    score->parts = (tb_mx_part *)tb_arena_try_calloc(arena, score->part_count, sizeof(tb_mx_part),
                                                     TB_ALIGN_OF(tb_mx_part));
    score->by_id = (size_t *)tb_arena_try_calloc(arena, score->part_count, sizeof(size_t),
                                                 TB_ALIGN_OF(size_t));
    if (score->parts == NULL || score->by_id == NULL || !tb_mx_read_groups(score, list, arena))
    {
        return tb_mx_fail_memory_of(error);
    }
    for (tb_xml_node node = tb_xml_child(document, list, name); node != TB_XML_NO_NODE;
         node = tb_xml_next_named(document, node, name))
    {
        tb_musicxml_part *const part = &score->parts[index].shown;
        part->node = node;
        part->id = tb_mx_attribute_of(document, node, TB_TEXT("id"));
        part->name = tb_mx_child_text(document, node, TB_TEXT("part-name"));
        part->abbreviation = tb_mx_child_text(document, node, TB_TEXT("part-abbreviation"));
        score->by_id[index] = index;
        index++;
    }
    tb_sort(score->by_id, score->part_count, sizeof(size_t), tb_mx_compare_parts, score->parts);
    return TB_MUSICXML_OK;
}

/* Find the part that a `part` element is the music of. Parts mostly come in the order they are
 * listed in, so the search begins where the last one ended. */
static tb_musicxml_result tb_mx_refer(const tb_musicxml_score *score, tb_xml_node node,
                                      size_t guess, size_t *index, tb_musicxml_error *error)
{
    const tb_text id = tb_mx_attribute_of(score->document, node, TB_TEXT("id"));
    if (guess < score->part_count && tb_text_equal(score->parts[guess].shown.id, id))
    {
        *index = guess;
        return TB_MUSICXML_OK;
    }
    if (tb_musicxml_find_part(score, id, index))
    {
        return TB_MUSICXML_OK;
    }
    tb_mx_copy(error->attribute, sizeof(error->attribute), TB_TEXT("id"));
    tb_mx_copy(error->value, sizeof(error->value), id);
    tb_mx_copy(error->expected, sizeof(error->expected), TB_TEXT("the id of a `score-part`"));
    return tb_mx_fail_at(error, score->document, TB_MUSICXML_INVALID,
                         TB_MUSICXML_FAULT_PART_REFERENCE, node,
                         "the id is not that of a part of the part list");
}

/* Make room for a part's measures, and return it; NULL when there is no more memory. */
static tb_xml_node *tb_mx_begin_part(const tb_musicxml_score *score, tb_mx_part *part,
                                     tb_arena *arena)
{
    part->measures = (tb_xml_node *)tb_arena_try_calloc(
        arena, score->measure_count, sizeof(tb_xml_node), TB_ALIGN_OF(tb_xml_node));
    part->shown.measure_count = score->measure_count;
    return part->measures;
}

static tb_musicxml_result tb_mx_fail_part(const tb_musicxml_score *score, tb_musicxml_result result,
                                          tb_musicxml_fault fault, tb_xml_node node,
                                          const char *reason, tb_musicxml_error *error)
{
    return tb_mx_fail_at(error, score->document, result, fault, node, reason);
}

/* A partwise score: each part with all its measures. */
static tb_musicxml_result tb_mx_read_partwise(tb_musicxml_score *score, tb_arena *arena,
                                              tb_musicxml_error *error)
{
    const tb_xml_document *const document = score->document;
    const tb_text name = TB_TEXT("part");
    size_t guess = 0;
    for (tb_xml_node node = tb_xml_child(document, tb_xml_root(document), name);
         node != TB_XML_NO_NODE; node = tb_xml_next_named(document, node, name))
    {
        const size_t count = tb_mx_count(document, node, TB_TEXT("measure"));
        size_t index = 0;
        size_t measure = 0;
        tb_mx_part *part = NULL;
        tb_xml_node *measures = NULL;
        const tb_musicxml_result result = tb_mx_refer(score, node, guess, &index, error);
        if (result != TB_MUSICXML_OK)
        {
            return result;
        }
        part = &score->parts[index];
        if (part->measures != NULL)
        {
            return tb_mx_fail_part(score, TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_DUPLICATE_PART,
                                   node, "the part's music is there twice", error);
        }
        if (score->measure_count == 0)
        {
            score->measure_count = count;
        }
        if (count != score->measure_count)
        {
            return tb_mx_fail_part(
                score, TB_MUSICXML_UNSUPPORTED, TB_MUSICXML_FAULT_PART_LENGTH, node,
                "parts with different counts of measures are not supported", error);
        }
        measures = tb_mx_begin_part(score, part, arena);
        if (measures == NULL)
        {
            return tb_mx_fail_memory_of(error);
        }
        for (tb_xml_node child = tb_xml_child(document, node, TB_TEXT("measure"));
             child != TB_XML_NO_NODE;
             child = tb_xml_next_named(document, child, TB_TEXT("measure")))
        {
            measures[measure++] = child;
        }
        guess = index + 1;
    }
    return TB_MUSICXML_OK;
}

/* A timewise score: each measure with all its parts. */
static tb_musicxml_result tb_mx_read_timewise(tb_musicxml_score *score, tb_arena *arena,
                                              tb_musicxml_error *error)
{
    const tb_xml_document *const document = score->document;
    const tb_text name = TB_TEXT("measure");
    const tb_xml_node root = tb_xml_root(document);
    size_t measure = 0;
    size_t first_count = 0;
    score->measure_count = tb_mx_count(document, root, name);
    for (tb_xml_node node = tb_xml_child(document, root, name); node != TB_XML_NO_NODE;
         node = tb_xml_next_named(document, node, name))
    {
        size_t count = 0;
        size_t index = 0;
        for (tb_xml_node child = tb_xml_child(document, node, TB_TEXT("part"));
             child != TB_XML_NO_NODE; child = tb_xml_next_named(document, child, TB_TEXT("part")))
        {
            tb_mx_part *part = NULL;
            tb_xml_node *measures = NULL;
            const tb_musicxml_result result = tb_mx_refer(score, child, count, &index, error);
            if (result != TB_MUSICXML_OK)
            {
                return result;
            }
            part = &score->parts[index];
            measures = part->measures;
            if (measures == NULL && measure > 0)
            {
                return tb_mx_fail_part(
                    score, TB_MUSICXML_UNSUPPORTED, TB_MUSICXML_FAULT_PART_LENGTH, child,
                    "a part that is not in every measure is not supported", error);
            }
            if (measures == NULL)
            {
                measures = tb_mx_begin_part(score, part, arena);
            }
            if (measures == NULL)
            {
                return tb_mx_fail_memory_of(error);
            }
            if (measures[measure] != TB_XML_NO_NODE)
            {
                return tb_mx_fail_part(score, TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_DUPLICATE_PART,
                                       child, "the part is in the measure twice", error);
            }
            measures[measure] = child;
            count++;
        }
        if (measure == 0)
        {
            first_count = count;
        }
        /* Each part here was in the first measure, and comes once: the counts tell of one that
         * is missing. */
        if (count != first_count)
        {
            return tb_mx_fail_part(score, TB_MUSICXML_UNSUPPORTED, TB_MUSICXML_FAULT_PART_LENGTH,
                                   node, "a part that is not in every measure is not supported",
                                   error);
        }
        measure++;
    }
    return TB_MUSICXML_OK;
}

/* -------------------------------------------------------------------------
 * What a score says of itself.
 * ------------------------------------------------------------------------- */

/* Keep a text that is the first of its kind. */
static void tb_mx_keep_first(tb_text *kept, tb_text text)
{
    if (kept->length == 0)
    {
        *kept = text;
    }
}

static void tb_mx_read_info(tb_musicxml_score *score)
{
    const tb_xml_document *const document = score->document;
    const tb_xml_node root = tb_xml_root(document);
    const tb_xml_node work = tb_xml_child(document, root, TB_TEXT("work"));
    const tb_xml_node identity = tb_xml_child(document, root, TB_TEXT("identification"));
    const tb_xml_node encoding = tb_xml_child(document, identity, TB_TEXT("encoding"));
    const tb_text creator = TB_TEXT("creator");
    tb_musicxml_info *const info = &score->info;
    info->version = tb_mx_attribute_of(document, root, TB_TEXT("version"));
    tb_mx_keep_first(&info->version, TB_TEXT("1.0"));
    info->is_timewise = tb_text_equal(tb_xml_name(document, root), TB_TEXT("score-timewise"));
    info->work_title = tb_mx_child_text(document, work, TB_TEXT("work-title"));
    info->work_number = tb_mx_child_text(document, work, TB_TEXT("work-number"));
    info->movement_title = tb_mx_child_text(document, root, TB_TEXT("movement-title"));
    info->movement_number = tb_mx_child_text(document, root, TB_TEXT("movement-number"));
    info->title = info->movement_title;
    tb_mx_keep_first(&info->title, info->work_title);
    info->rights = tb_mx_child_text(document, identity, TB_TEXT("rights"));
    info->software = tb_mx_child_text(document, encoding, TB_TEXT("software"));
    info->encoding_date = tb_mx_child_text(document, encoding, TB_TEXT("encoding-date"));
    for (tb_xml_node node = tb_xml_child(document, identity, creator); node != TB_XML_NO_NODE;
         node = tb_xml_next_named(document, node, creator))
    {
        const tb_text type = tb_mx_attribute_of(document, node, TB_TEXT("type"));
        const tb_text name = tb_mx_trim(tb_xml_text(document, node));
        if (tb_text_equal(type, TB_TEXT("composer")))
        {
            tb_mx_keep_first(&info->composer, name);
        }
        else if (tb_text_equal(type, TB_TEXT("lyricist")) || tb_text_equal(type, TB_TEXT("poet")))
        {
            tb_mx_keep_first(&info->lyricist, name);
        }
        else if (tb_text_equal(type, TB_TEXT("arranger")))
        {
            tb_mx_keep_first(&info->arranger, name);
        }
    }
}

/* -------------------------------------------------------------------------
 * Reading.
 * ------------------------------------------------------------------------- */

/* Read a score from a document that holds to the schema. */
static tb_musicxml_result tb_mx_read_document(const tb_xml_document *document,
                                              const uint16_t *elements, tb_arena *arena,
                                              const tb_musicxml_score **score,
                                              tb_musicxml_error *error)
{
    tb_musicxml_result result = TB_MUSICXML_OK;
    tb_musicxml_score *const read = (tb_musicxml_score *)tb_arena_try_calloc(
        arena, 1, sizeof(tb_musicxml_score), TB_ALIGN_OF(tb_musicxml_score));
    if (read == NULL)
    {
        return tb_mx_fail_memory_of(error);
    }
    read->document = document;
    read->elements = elements;
    tb_mx_read_info(read);
    result = tb_mx_list_parts(read, arena, error);
    if (result != TB_MUSICXML_OK)
    {
        return result;
    }
    result = read->info.is_timewise ? tb_mx_read_timewise(read, arena, error)
                                    : tb_mx_read_partwise(read, arena, error);
    if (result == TB_MUSICXML_OK)
    {
        result = tb_mx_read_notes(read, arena, error);
    }
    read->elements = NULL;
    if (result == TB_MUSICXML_OK)
    {
        *score = read;
    }
    return result;
}

/* Read a score from XML into an arena, which a failure leaves with a part of it. */
static tb_musicxml_result tb_mx_read_xml(const void *bytes, size_t length, size_t max_length,
                                         const tb_allocator *allocator, tb_arena *arena,
                                         const tb_musicxml_score **score, tb_musicxml_error *error)
{
    const tb_xml_document *document = NULL;
    uint16_t *elements = NULL;
    size_t count = 0;
    tb_musicxml_result result = tb_mx_parse(bytes, length, max_length, arena, &document, error);
    if (result != TB_MUSICXML_OK)
    {
        return result;
    }
    /* Nodes are numbered from 1. */
    count = tb_xml_node_count(document) + 1;
    elements = (uint16_t *)tb_allocator_try_calloc(allocator, count, sizeof(uint16_t),
                                                   TB_ALIGN_OF(uint16_t));
    if (elements == NULL)
    {
        return tb_mx_fail_memory_of(error);
    }
    result = tb_mx_check(document, allocator, elements, error);
    if (result == TB_MUSICXML_OK)
    {
        result = tb_mx_read_document(document, elements, arena, score, error);
    }
    tb_allocator_free_array(allocator, elements, count, sizeof(uint16_t), TB_ALIGN_OF(uint16_t));
    return result;
}

tb_musicxml_result tb_musicxml_read(const void *bytes, size_t length,
                                    const tb_musicxml_options *options, tb_arena *arena,
                                    const tb_musicxml_score **score, tb_musicxml_error *error)
{
    const tb_allocator allocator =
        tb_allocator_resolve(options != NULL ? options->allocator : NULL);
    const size_t max_length = options != NULL && options->max_length > 0
                                  ? options->max_length
                                  : TB_XML_DEFAULT_MAX_LENGTH;
    tb_musicxml_error found = TB_ZERO;
    tb_musicxml_result result = TB_MUSICXML_OK;
    tb_arena_mark mark = TB_ZERO;
    unsigned char *unpacked = NULL;
    size_t unpacked_length = 0;
    TB_ASSERT(arena != NULL && score != NULL);
    TB_ASSERT(bytes != NULL || length == 0);
    *score = NULL;
    found.reason = "";
    mark = tb_arena_get_mark(arena);
    if (tb_mx_is_archive(bytes, length))
    {
        result = tb_mx_unpack(bytes, length, max_length, &allocator, &unpacked, &unpacked_length,
                              &found);
        bytes = unpacked;
        length = unpacked_length;
    }
    if (result == TB_MUSICXML_OK)
    {
        result = tb_mx_read_xml(bytes, length, max_length, &allocator, arena, score, &found);
    }
    if (unpacked != NULL)
    {
        tb_allocator_free(&allocator, unpacked, unpacked_length + 1, 1);
    }
    if (result != TB_MUSICXML_OK)
    {
        tb_arena_rewind(arena, mark);
    }
    if (error != NULL)
    {
        *error = found;
    }
    return result;
}

/* -------------------------------------------------------------------------
 * Accessors.
 * ------------------------------------------------------------------------- */

const tb_xml_document *tb_musicxml_document(const tb_musicxml_score *score)
{
    TB_ASSERT(score != NULL);
    return score->document;
}

const tb_musicxml_info *tb_musicxml_info_of(const tb_musicxml_score *score)
{
    TB_ASSERT(score != NULL);
    return &score->info;
}

size_t tb_musicxml_part_count(const tb_musicxml_score *score)
{
    TB_ASSERT(score != NULL);
    return score->part_count;
}

void tb_musicxml_part_at(const tb_musicxml_score *score, size_t index, tb_musicxml_part *part)
{
    TB_ASSERT(score != NULL && part != NULL && index < score->part_count);
    *part = score->parts[index].shown;
}

bool tb_musicxml_find_part(const tb_musicxml_score *score, tb_text id, size_t *index)
{
    size_t low = 0;
    size_t high = 0;
    TB_ASSERT(score != NULL && index != NULL);
    high = score->part_count;
    while (low < high)
    {
        const size_t middle = low + (high - low) / 2;
        const size_t at = score->by_id[middle];
        const int order = tb_text_compare(score->parts[at].shown.id, id);
        if (order == 0)
        {
            *index = at;
            return true;
        }
        if (order < 0)
        {
            low = middle + 1;
        }
        else
        {
            high = middle;
        }
    }
    return false;
}

size_t tb_musicxml_measure_count(const tb_musicxml_score *score)
{
    TB_ASSERT(score != NULL);
    return score->measure_count;
}

void tb_musicxml_measure_at(const tb_musicxml_score *score, size_t part, size_t index,
                            tb_musicxml_measure *measure)
{
    tb_xml_node numbered = TB_XML_NO_NODE;
    TB_ASSERT(score != NULL && measure != NULL && part < score->part_count);
    TB_ASSERT(index < score->parts[part].shown.measure_count);
    memset(measure, 0, sizeof(*measure));
    measure->node = score->parts[part].measures[index];
    /* In a timewise score the measure is what holds the part. */
    numbered =
        score->info.is_timewise ? tb_xml_parent(score->document, measure->node) : measure->node;
    measure->number = tb_mx_attribute_of(score->document, numbered, TB_TEXT("number"));
    measure->is_implicit = tb_text_equal(
        tb_mx_attribute_of(score->document, numbered, TB_TEXT("implicit")), TB_TEXT("yes"));
    measure->start = score->times[index].start;
    measure->length = score->times[index].length;
    measure->first_note = score->parts[part].first_notes[index];
    measure->note_count = score->parts[part].first_notes[index + 1] - measure->first_note;
}
