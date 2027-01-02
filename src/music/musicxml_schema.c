/* A score against the schema: a walk over its elements that keeps, for each
 * one open, the place among its children the schema's automaton is at. */
#include "musicxml_internal.h"

#include "badger/assert.h"
#include "badger/sort.h"

#include <string.h>

#define TB_MX_XLINK TB_TEXT("http://www.w3.org/1999/xlink")
#define TB_MX_XSI TB_TEXT("http://www.w3.org/2001/XMLSchema-instance")
#define TB_MX_FIRST_NAMES 64
/* Moves that are remembered, a power of two. */
#define TB_MX_MEMORIES 1024

/* An element that is open. */
typedef struct tb_mx_frame
{
    tb_xml_node node;
    tb_xml_node child; /* The next node in it to check. */
    const tb_mx_type *type;
    size_t state; /* An index of tb_mx_states. */
} tb_mx_frame;

/* An ID an element has, or one it refers to. */
typedef struct tb_mx_name
{
    tb_text text;
    tb_xml_node node;
    uint32_t attribute; /* An index of tb_mx_attributes. */
} tb_mx_name;

typedef struct tb_mx_names
{
    tb_mx_name *items;
    size_t count;
    size_t capacity;
} tb_mx_names;

typedef struct tb_mx_checker
{
    const tb_xml_document *document;
    const tb_allocator *allocator;
    tb_mx_names ids;
    tb_mx_names references;
    uint16_t *elements; /* For each node, which element it is; or NULL. */
    /* The moves that were last made, each where its state and its name lead. Files say the same
     * things again and again, and a move that is remembered is not searched for. */
    uint16_t moves[TB_MX_MEMORIES];
    tb_musicxml_error error;
} tb_mx_checker;

/* -------------------------------------------------------------------------
 * Errors.
 * ------------------------------------------------------------------------- */

/* Say which part and measure a node is in: the nearest of each that holds it, or it itself. */
static void tb_mx_place(tb_musicxml_error *error, const tb_xml_document *document, tb_xml_node node)
{
    for (; node != TB_XML_NO_NODE; node = tb_xml_parent(document, node))
    {
        const tb_text name = tb_xml_name(document, node);
        tb_text value = TB_ZERO;
        if (error->part[0] == '\0' && tb_text_equal(name, TB_TEXT("part")) &&
            tb_xml_find_attribute(document, node, TB_TEXT("id"), &value))
        {
            tb_mx_copy(error->part, sizeof(error->part), value);
        }
        if (error->measure[0] == '\0' && tb_text_equal(name, TB_TEXT("measure")) &&
            tb_xml_find_attribute(document, node, TB_TEXT("number"), &value))
        {
            tb_mx_copy(error->measure, sizeof(error->measure), value);
        }
    }
}

tb_musicxml_result tb_mx_fail_at(tb_musicxml_error *error, const tb_xml_document *document,
                                 tb_musicxml_result result, tb_musicxml_fault fault,
                                 tb_xml_node node, const char *reason)
{
    error->result = result;
    error->fault = fault;
    error->reason = reason;
    error->offset = tb_xml_locate(document, node, &error->line, &error->column);
    tb_mx_copy(error->element, sizeof(error->element), tb_xml_name(document, node));
    tb_mx_place(error, document, node);
    return result;
}

static tb_musicxml_result tb_mx_fail(tb_mx_checker *checker, tb_musicxml_result result,
                                     tb_musicxml_fault fault, tb_xml_node node, const char *reason)
{
    return tb_mx_fail_at(&checker->error, checker->document, result, fault, node, reason);
}

tb_musicxml_result tb_mx_fail_file(tb_musicxml_error *error, tb_musicxml_result result,
                                   tb_musicxml_fault fault, const char *reason)
{
    memset(error, 0, sizeof(*error));
    error->result = result;
    error->fault = fault;
    error->reason = reason;
    return result;
}

static tb_musicxml_result tb_mx_fail_attribute(tb_mx_checker *checker, tb_musicxml_result result,
                                               tb_musicxml_fault fault, tb_xml_node node,
                                               const char *reason, tb_text name, tb_text value)
{
    tb_mx_copy(checker->error.attribute, sizeof(checker->error.attribute), name);
    tb_mx_copy(checker->error.value, sizeof(checker->error.value), value);
    return tb_mx_fail(checker, result, fault, node, reason);
}

static tb_musicxml_result tb_mx_fail_memory(tb_mx_checker *checker)
{
    return tb_mx_fail_file(&checker->error, TB_MUSICXML_NO_MEMORY, TB_MUSICXML_FAULT_MEMORY,
                           "there is no more memory");
}

/* Say which elements may come where a frame is. */
static void tb_mx_expect_children(tb_mx_checker *checker, const tb_mx_frame *frame)
{
    const tb_mx_state *const state = &tb_mx_states[frame->state];
    char *const output = checker->error.expected;
    const size_t size = sizeof(checker->error.expected);
    if (state->move_count == 0)
    {
        tb_mx_copy(output, size, TB_TEXT("nothing more"));
        return;
    }
    for (size_t index = 0; index < state->move_count; index++)
    {
        const tb_mx_move *const move = &tb_mx_moves[state->first_move + index];
        if (!tb_mx_add_name(output, size, tb_mx_elements[move->element]))
        {
            return;
        }
    }
}

/* -------------------------------------------------------------------------
 * Names.
 * ------------------------------------------------------------------------- */

static bool tb_mx_keep_name(const tb_mx_checker *checker, tb_mx_names *names, tb_text text,
                            tb_xml_node node, uint32_t attribute)
{
    if (names->count == names->capacity)
    {
        const size_t capacity = names->capacity > 0 ? names->capacity * 2 : TB_MX_FIRST_NAMES;
        tb_mx_name *const items = (tb_mx_name *)tb_allocator_try_realloc(
            checker->allocator, names->items, names->capacity * sizeof(tb_mx_name),
            capacity * sizeof(tb_mx_name), TB_ALIGN_OF(tb_mx_name));
        if (items == NULL)
        {
            return false;
        }
        names->items = items;
        names->capacity = capacity;
    }
    names->items[names->count].text = text;
    names->items[names->count].node = node;
    names->items[names->count].attribute = attribute;
    names->count++;
    return true;
}

static void tb_mx_release_names(const tb_mx_checker *checker, tb_mx_names *names)
{
    tb_allocator_free(checker->allocator, names->items, names->capacity * sizeof(tb_mx_name),
                      TB_ALIGN_OF(tb_mx_name));
}

/* By text, and of one text by their order in the score. */
static int tb_mx_compare_names(const void *left, const void *right, void *context)
{
    const tb_mx_name *const one = (const tb_mx_name *)left;
    const tb_mx_name *const other = (const tb_mx_name *)right;
    const int order = tb_text_compare(one->text, other->text);
    (void)context;
    if (order != 0)
    {
        return order;
    }
    return one->node < other->node ? -1 : one->node > other->node;
}

static tb_musicxml_result tb_mx_check_names(tb_mx_checker *checker)
{
    const tb_mx_names *const ids = &checker->ids;
    const tb_mx_name *again = NULL;
    if (ids->count > 1)
    {
        tb_sort(ids->items, ids->count, sizeof(tb_mx_name), tb_mx_compare_names, NULL);
    }
    for (size_t index = 1; index < ids->count; index++)
    {
        const tb_mx_name *const id = &ids->items[index];
        if (tb_text_equal(ids->items[index - 1].text, id->text) &&
            (again == NULL || id->node < again->node))
        {
            again = id;
        }
    }
    if (again != NULL)
    {
        return tb_mx_fail_attribute(checker, TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_DUPLICATE_ID,
                                    again->node, "an element before it has the same id",
                                    tb_mx_attributes[again->attribute], again->text);
    }
    for (size_t index = 0; index < checker->references.count; index++)
    {
        const tb_mx_name *const reference = &checker->references.items[index];
        tb_mx_name first = *reference;
        size_t found = 0;
        first.node = TB_XML_NO_NODE;
        if (ids->count > 0)
        {
            found = tb_sort_lower_bound(ids->items, ids->count, sizeof(tb_mx_name), &first,
                                        tb_mx_compare_names, NULL);
        }
        if (found == ids->count || !tb_text_equal(ids->items[found].text, reference->text))
        {
            return tb_mx_fail_attribute(checker, TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_UNKNOWN_ID,
                                        reference->node, "no element has the id it refers to",
                                        tb_mx_attributes[reference->attribute], reference->text);
        }
    }
    return TB_MUSICXML_OK;
}

/* -------------------------------------------------------------------------
 * Attributes.
 * ------------------------------------------------------------------------- */

/* The namespace a prefix stands for at a node; empty for a prefix that stands for none. */
static tb_text tb_mx_namespace_of(const tb_xml_document *document, tb_xml_node node, tb_text prefix)
{
    const tb_text declaration = TB_TEXT("xmlns:");
    tb_text name = TB_ZERO;
    tb_text value = TB_ZERO;
    for (; node != TB_XML_NO_NODE; node = tb_xml_parent(document, node))
    {
        const size_t count = tb_xml_attribute_count(document, node);
        for (size_t index = 0; index < count; index++)
        {
            tb_xml_attribute_at(document, node, index, &name, &value);
            if (tb_text_starts_with(name, declaration) &&
                tb_text_equal(tb_text_sub(name, declaration.length, TB_TEXT_END), prefix))
            {
                return value;
            }
        }
    }
    return tb_text_make(NULL, 0);
}

/* Check an attribute the element's type does not have by that name. */
static tb_musicxml_result tb_mx_check_other_attribute(tb_mx_checker *checker, tb_xml_node node,
                                                      tb_text name, tb_text value)
{
    tb_text prefix = TB_ZERO;
    tb_text local = TB_ZERO;
    if (tb_text_equal(name, TB_TEXT("xmlns")))
    {
        if (value.length == 0)
        {
            return TB_MUSICXML_OK;
        }
        return tb_mx_fail_attribute(checker, TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_NAMESPACE, node,
                                    "MusicXML's elements are in no namespace", name, value);
    }
    if (tb_text_starts_with(name, TB_TEXT("xmlns:")))
    {
        return TB_MUSICXML_OK;
    }
    if (tb_text_cut(name, TB_TEXT(":"), &prefix, &local))
    {
        const tb_text space = tb_mx_namespace_of(checker->document, node, prefix);
        if (tb_text_equal(space, TB_MX_XSI))
        {
            if (tb_text_equal(local, TB_TEXT("noNamespaceSchemaLocation")) ||
                tb_text_equal(local, TB_TEXT("schemaLocation")))
            {
                return TB_MUSICXML_OK;
            }
            if (tb_text_equal(local, TB_TEXT("type")) || tb_text_equal(local, TB_TEXT("nil")))
            {
                return tb_mx_fail_attribute(
                    checker, TB_MUSICXML_UNSUPPORTED, TB_MUSICXML_FAULT_INSTANCE_TYPE, node,
                    "a type given in the document is not supported", name, value);
            }
        }
        if (tb_text_equal(space, TB_MX_XLINK) && !tb_text_equal(prefix, TB_TEXT("xlink")))
        {
            return tb_mx_fail_attribute(
                checker, TB_MUSICXML_UNSUPPORTED, TB_MUSICXML_FAULT_NAMESPACE, node,
                "a prefix other than `xlink` for XLink is not supported", name, value);
        }
    }
    return tb_mx_fail_attribute(checker, TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_UNKNOWN_ATTRIBUTE,
                                node, "the element has no such attribute", name, value);
}

/* Which of a type's attributes has a name, or how many it has when none does. */
static size_t tb_mx_find_allowed(const tb_mx_type *type, tb_text name)
{
    const tb_mx_allowed *const allowed = &tb_mx_allowed_attributes[type->first_attribute];
    size_t low = 0;
    size_t high = type->attribute_count;
    while (low < high)
    {
        const size_t middle = low + (high - low) / 2;
        const int order = tb_text_compare(tb_mx_attributes[allowed[middle].attribute], name);
        if (order == 0)
        {
            return middle;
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
    return type->attribute_count;
}

static tb_musicxml_result tb_mx_check_attribute(tb_mx_checker *checker, tb_xml_node node,
                                                const tb_mx_allowed *allowed, tb_text value)
{
    const tb_mx_base base = tb_mx_values[allowed->value].base;
    const tb_text name = tb_mx_attributes[allowed->attribute];
    if (tb_text_starts_with(name, TB_TEXT("xlink:")) &&
        !tb_text_equal(tb_mx_namespace_of(checker->document, node, TB_TEXT("xlink")), TB_MX_XLINK))
    {
        return tb_mx_fail_attribute(checker, TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_NAMESPACE, node,
                                    "the prefix `xlink` is not declared as XLink's", name, value);
    }
    if (!tb_mx_is_value(value, allowed->value))
    {
        tb_mx_describe_value(allowed->value, checker->error.expected,
                             sizeof(checker->error.expected));
        return tb_mx_fail_attribute(checker, TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_VALUE, node,
                                    "the attribute may not have this value", name, value);
    }
    if (base == TB_MX_ID || base == TB_MX_IDREF)
    {
        tb_mx_names *const names = base == TB_MX_ID ? &checker->ids : &checker->references;
        if (!tb_mx_keep_name(checker, names, tb_mx_trim(value), node, allowed->attribute))
        {
            return tb_mx_fail_memory(checker);
        }
    }
    return TB_MUSICXML_OK;
}

static tb_musicxml_result tb_mx_check_attributes(tb_mx_checker *checker, tb_xml_node node,
                                                 const tb_mx_type *type)
{
    const tb_mx_allowed *const allowed = &tb_mx_allowed_attributes[type->first_attribute];
    const size_t count = tb_xml_attribute_count(checker->document, node);
    uint32_t seen = 0;
    TB_ASSERT(type->attribute_count <= TB_MX_MAX_ATTRIBUTES);
    for (size_t index = 0; index < count; index++)
    {
        tb_text name = TB_ZERO;
        tb_text value = TB_ZERO;
        size_t found = 0;
        tb_musicxml_result result = TB_MUSICXML_OK;
        tb_xml_attribute_at(checker->document, node, index, &name, &value);
        found = tb_mx_find_allowed(type, name);
        if (found < type->attribute_count)
        {
            seen |= UINT32_C(1) << found;
            result = tb_mx_check_attribute(checker, node, &allowed[found], value);
        }
        else
        {
            result = tb_mx_check_other_attribute(checker, node, name, value);
        }
        if (result != TB_MUSICXML_OK)
        {
            return result;
        }
    }
    for (size_t index = 0; index < type->attribute_count; index++)
    {
        if (allowed[index].required && (seen & (UINT32_C(1) << index)) == 0)
        {
            tb_mx_describe_value(allowed[index].value, checker->error.expected,
                                 sizeof(checker->error.expected));
            return tb_mx_fail_attribute(
                checker, TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_MISSING_ATTRIBUTE, node,
                "the element must have this attribute", tb_mx_attributes[allowed[index].attribute],
                tb_text_make(NULL, 0));
        }
    }
    return TB_MUSICXML_OK;
}

/* -------------------------------------------------------------------------
 * Elements.
 * ------------------------------------------------------------------------- */

static bool tb_mx_is_known(tb_text name)
{
    size_t low = 0;
    size_t high = TB_MX_ELEMENT_COUNT;
    while (low < high)
    {
        const size_t middle = low + (high - low) / 2;
        const int order = tb_text_compare(tb_mx_elements[middle], name);
        if (order == 0)
        {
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

static const tb_mx_move *tb_mx_find_move(const tb_mx_state *state, tb_text name)
{
    size_t low = state->first_move;
    size_t high = low + state->move_count;
    while (low < high)
    {
        const size_t middle = low + (high - low) / 2;
        const int order = tb_text_compare(tb_mx_elements[tb_mx_moves[middle].element], name);
        if (order == 0)
        {
            return &tb_mx_moves[middle];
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
    return NULL;
}

/* Find a move among those remembered, and else by halves. */
static const tb_mx_move *tb_mx_recall_move(tb_mx_checker *checker, size_t state, tb_text name)
{
    const tb_mx_state *const from = &tb_mx_states[state];
    /* No name is empty. */
    const size_t mixed = state * 31 + name.length * 7 + (size_t)(unsigned char)name.bytes[0] +
                         (size_t)(unsigned char)name.bytes[name.length - 1] * 5;
    uint16_t *const memory = &checker->moves[mixed & (TB_MX_MEMORIES - 1)];
    const tb_mx_move *move = &tb_mx_moves[*memory];
    if (*memory >= from->first_move && *memory - from->first_move < from->move_count &&
        tb_text_equal(tb_mx_elements[move->element], name))
    {
        return move;
    }
    move = tb_mx_find_move(from, name);
    if (move != NULL)
    {
        *memory = (uint16_t)(move - tb_mx_moves);
    }
    return move;
}

static tb_musicxml_result tb_mx_fail_child(tb_mx_checker *checker, const tb_mx_frame *frame,
                                           tb_xml_node child)
{
    const bool known = tb_mx_is_known(tb_xml_name(checker->document, child));
    tb_mx_expect_children(checker, frame);
    return tb_mx_fail(
        checker, TB_MUSICXML_INVALID,
        known ? TB_MUSICXML_FAULT_UNEXPECTED_ELEMENT : TB_MUSICXML_FAULT_UNKNOWN_ELEMENT, child,
        known ? "the element may not be here" : "MusicXML has no such element");
}

/* Check an element that holds a value and nothing else. */
static tb_musicxml_result tb_mx_check_text(tb_mx_checker *checker, tb_xml_node node, size_t kind)
{
    tb_xml_node text = TB_XML_NO_NODE;
    tb_text value = TB_ZERO;
    for (tb_xml_node child = tb_xml_first(checker->document, node); child != TB_XML_NO_NODE;
         child = tb_xml_next(checker->document, child))
    {
        const tb_xml_kind is = tb_xml_kind_of(checker->document, child);
        if (is == TB_XML_ELEMENT)
        {
            tb_mx_describe_value(kind, checker->error.expected, sizeof(checker->error.expected));
            return tb_mx_fail(checker, TB_MUSICXML_INVALID,
                              tb_mx_is_known(tb_xml_name(checker->document, child))
                                  ? TB_MUSICXML_FAULT_UNEXPECTED_ELEMENT
                                  : TB_MUSICXML_FAULT_UNKNOWN_ELEMENT,
                              child, "an element is where only a value may be");
        }
        if (is == TB_XML_TEXT)
        {
            if (text != TB_XML_NO_NODE)
            {
                return tb_mx_fail(checker, TB_MUSICXML_UNSUPPORTED, TB_MUSICXML_FAULT_DIVIDED_VALUE,
                                  node, "a value that a kept comment divides is not supported");
            }
            text = child;
            value = tb_xml_text(checker->document, child);
        }
    }
    if (!tb_mx_is_value(value, kind))
    {
        tb_mx_describe_value(kind, checker->error.expected, sizeof(checker->error.expected));
        tb_mx_copy(checker->error.value, sizeof(checker->error.value), value);
        return tb_mx_fail(checker, TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_VALUE, node,
                          "the element may not have this value");
    }
    return TB_MUSICXML_OK;
}

/* Check text between elements: white space alone, and nothing at all in an element that is always
 * empty. */
static tb_musicxml_result tb_mx_check_space(tb_mx_checker *checker, const tb_mx_frame *frame,
                                            tb_xml_node text)
{
    const tb_text value = tb_xml_text(checker->document, text);
    const bool empty = tb_mx_states[frame->type->first_state].move_count == 0;
    if (!empty && tb_mx_trim(value).length == 0)
    {
        return TB_MUSICXML_OK;
    }
    tb_mx_expect_children(checker, frame);
    tb_mx_copy(checker->error.value, sizeof(checker->error.value), value);
    return tb_mx_fail(checker, TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_UNEXPECTED_TEXT, frame->node,
                      empty ? "the element must be empty" : "the element may hold no text");
}

/* Check an element's attributes, and its value when it has one. */
static tb_musicxml_result tb_mx_enter(tb_mx_checker *checker, tb_mx_frame *frame, tb_xml_node node,
                                      size_t type)
{
    const tb_musicxml_result result = tb_mx_check_attributes(checker, node, &tb_mx_types[type]);
    frame->node = node;
    frame->type = &tb_mx_types[type];
    frame->state = frame->type->first_state;
    frame->child = TB_XML_NO_NODE;
    if (result != TB_MUSICXML_OK)
    {
        return result;
    }
    if (frame->type->text != TB_MX_NONE)
    {
        return tb_mx_check_text(checker, node, frame->type->text);
    }
    frame->child = tb_xml_first(checker->document, node);
    return TB_MUSICXML_OK;
}

static tb_musicxml_result tb_mx_leave(tb_mx_checker *checker, const tb_mx_frame *frame)
{
    if (frame->type->text != TB_MX_NONE || tb_mx_states[frame->state].accepting)
    {
        return TB_MUSICXML_OK;
    }
    tb_mx_expect_children(checker, frame);
    return tb_mx_fail(checker, TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_MISSING_ELEMENT, frame->node,
                      "the element ends before one it must hold");
}

static tb_musicxml_result tb_mx_walk(tb_mx_checker *checker, tb_xml_node root, size_t type)
{
    tb_mx_frame frames[TB_MX_MAX_DEPTH];
    size_t depth = 1;
    tb_musicxml_result result = TB_MUSICXML_OK;
    memset(frames, 0, sizeof(frames));
    result = tb_mx_enter(checker, &frames[0], root, type);
    while (result == TB_MUSICXML_OK && depth > 0)
    {
        tb_mx_frame *const frame = &frames[depth - 1];
        const tb_xml_node child = frame->child;
        tb_xml_kind kind = TB_XML_ELEMENT;
        if (child == TB_XML_NO_NODE)
        {
            result = tb_mx_leave(checker, frame);
            depth--;
            continue;
        }
        frame->child = tb_xml_next(checker->document, child);
        kind = tb_xml_kind_of(checker->document, child);
        if (kind == TB_XML_TEXT)
        {
            result = tb_mx_check_space(checker, frame, child);
        }
        else if (kind == TB_XML_ELEMENT)
        {
            const tb_mx_move *const move =
                tb_mx_recall_move(checker, frame->state, tb_xml_name(checker->document, child));
            if (move == NULL)
            {
                return tb_mx_fail_child(checker, frame, child);
            }
            frame->state = frame->type->first_state + (size_t)move->next;
            if (checker->elements != NULL)
            {
                checker->elements[child] = move->element;
            }
            /* The schema's own nesting is the bound: no type holds itself. */
            TB_ASSERT(depth < TB_MX_MAX_DEPTH);
            result = tb_mx_enter(checker, &frames[depth], child, move->type);
            depth++;
        }
    }
    return result;
}

/* -------------------------------------------------------------------------
 * The score.
 * ------------------------------------------------------------------------- */

static tb_musicxml_result tb_mx_check_version(tb_mx_checker *checker, tb_xml_node root)
{
    static const tb_text versions[] = {TB_TEXT_INIT("1.0"), TB_TEXT_INIT("1.1"),
                                       TB_TEXT_INIT("2.0"), TB_TEXT_INIT("3.0"),
                                       TB_TEXT_INIT("3.1"), TB_TEXT_INIT("4.0")};
    /* What the schema says a score without the attribute is. */
    tb_text version = TB_TEXT("1.0");
    (void)tb_xml_find_attribute(checker->document, root, TB_TEXT("version"), &version);
    for (size_t index = 0; index < sizeof(versions) / sizeof(versions[0]); index++)
    {
        if (tb_text_equal(tb_mx_trim(version), versions[index]))
        {
            return TB_MUSICXML_OK;
        }
    }
    tb_mx_copy(checker->error.expected, sizeof(checker->error.expected),
               TB_TEXT("a version from `1.0` to `4.0`"));
    return tb_mx_fail_attribute(checker, TB_MUSICXML_UNSUPPORTED, TB_MUSICXML_FAULT_VERSION, root,
                                "this version of MusicXML is not supported", TB_TEXT("version"),
                                version);
}

static tb_musicxml_result tb_mx_check_score(tb_mx_checker *checker)
{
    const tb_xml_node root = tb_xml_root(checker->document);
    const tb_text name = tb_xml_name(checker->document, root);
    const bool partwise = tb_text_equal(name, tb_mx_elements[TB_MX_E_SCORE_PARTWISE]);
    tb_musicxml_result result = TB_MUSICXML_OK;
    if (!partwise && !tb_text_equal(name, tb_mx_elements[TB_MX_E_SCORE_TIMEWISE]))
    {
        /* A list of scores, which MusicXML has a schema of its own for. */
        const bool opus = tb_text_equal(name, TB_TEXT("opus"));
        tb_mx_copy(checker->error.expected, sizeof(checker->error.expected),
                   TB_TEXT("`score-partwise`, `score-timewise`"));
        return tb_mx_fail(checker, opus ? TB_MUSICXML_UNSUPPORTED : TB_MUSICXML_INVALID,
                          TB_MUSICXML_FAULT_ROOT, root,
                          opus ? "an opus, a list of scores, is not supported"
                               : "the root element is not a score");
    }
    result = tb_mx_check_version(checker, root);
    if (result != TB_MUSICXML_OK)
    {
        return result;
    }
    result = tb_mx_walk(checker, root, partwise ? TB_MX_T_SCORE_PARTWISE : TB_MX_T_SCORE_TIMEWISE);
    return result == TB_MUSICXML_OK ? tb_mx_check_names(checker) : result;
}

tb_musicxml_result tb_mx_check(const tb_xml_document *document, const tb_allocator *allocator,
                               uint16_t *elements, tb_musicxml_error *error)
{
    const tb_allocator memory = tb_allocator_resolve(allocator);
    tb_mx_checker checker = TB_ZERO;
    tb_musicxml_result result = TB_MUSICXML_OK;
    TB_ASSERT(document != NULL);
    checker.document = document;
    checker.allocator = &memory;
    checker.elements = elements;
    checker.error.reason = "";
    result = tb_mx_check_score(&checker);
    tb_mx_release_names(&checker, &checker.ids);
    tb_mx_release_names(&checker, &checker.references);
    if (error != NULL)
    {
        *error = checker.error;
    }
    return result;
}

tb_musicxml_result tb_musicxml_validate(const tb_xml_document *document,
                                        const tb_allocator *allocator, tb_musicxml_error *error)
{
    return tb_mx_check(document, allocator, NULL, error);
}

const char *tb_musicxml_result_name(tb_musicxml_result result)
{
    static const char *const names[] = {"ok",          "no memory", "invalid score",
                                        "unsupported", "too large", "output failed"};
    const size_t index = (size_t)result;
    return index < sizeof(names) / sizeof(names[0]) ? names[index] : "unknown result";
}

const char *tb_musicxml_fault_name(tb_musicxml_fault fault)
{
    static const char *const names[] = {"none",
                                        "memory",
                                        "root",
                                        "version",
                                        "namespace",
                                        "unknown-element",
                                        "unexpected-element",
                                        "missing-element",
                                        "unexpected-text",
                                        "unknown-attribute",
                                        "missing-attribute",
                                        "value",
                                        "duplicate-id",
                                        "unknown-id",
                                        "divided-value",
                                        "instance-type",
                                        "encoding",
                                        "markup",
                                        "truncated",
                                        "limit",
                                        "archive",
                                        "container",
                                        "part-reference",
                                        "duplicate-part",
                                        "part-length",
                                        "chord",
                                        "position",
                                        "range",
                                        "repeat",
                                        "instrument-reference"};
    const size_t index = (size_t)fault;
    return index < sizeof(names) / sizeof(names[0]) ? names[index] : "unknown fault";
}
