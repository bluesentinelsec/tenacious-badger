/* The home screen's tree of categories: each demo under its category's
 * parts, the categories and the demos in each sorted by name. */
#include "host_list.h"

#include "badger/memory.h"
#include "badger/str.h"
#include "badger/text.h"

#include <string.h>

/* Where the tree is, under the home screen. */
#define TB_HOST_LIST_PATH "list"

/* Bytes of a part of a category. */
#define TB_HOST_LIST_PART_CAPACITY 128u

/* The tree's column, in units: as wide as the home screen's list. */
#define TB_HOST_LIST_WIDTH 1600.0f

struct tb_host_list
{
    tb_widget tree;
    const tb_host_entry *entries;
    size_t count;
    tb_tree_item *items; /* Each demo's item, by its index. */
    size_t *order;       /* The demos' indices, sorted. */
    tb_tree_item last;   /* The focus item, when last looked at. */
    tb_host_list_focused *focused;
    tb_host_list_chosen *chosen;
    void *user;
    const char *const *categories; /* The top-level categories, in order. */
    size_t category_count;
};

/* The place of a category's first part among the top-level categories;
 * past them for none. */
static size_t tb_host_list_place(const tb_host_list *list, const char *category)
{
    const size_t slash = tb_str_find_char(category, 0, TB_STR_END, '/');
    const size_t length = slash == TB_STR_NOT_FOUND ? tb_str_length(category) : slash;

    for (size_t index = 0; index < list->category_count; index++)
    {
        const char *const name = list->categories[index];
        if (tb_str_length(name) == length && memcmp(name, category, length) == 0)
        {
            return index;
        }
    }
    return list->category_count;
}

/* Whether demo `a` goes before demo `b`: by top-level category in the
 * registry's order, then by the rest of the category, then by title. */
static bool tb_host_list_before(const tb_host_list *list, const tb_host_entry *a,
                                const tb_host_entry *b)
{
    const size_t place_a = tb_host_list_place(list, a->category);
    const size_t place_b = tb_host_list_place(list, b->category);
    const int category = tb_str_compare(a->category, b->category);

    if (place_a != place_b)
    {
        return place_a < place_b;
    }

    if (category != 0)
    {
        return category < 0;
    }
    return tb_str_compare(a->title, b->title) < 0;
}

/* The child of an item with a text, made where it would be in order of
 * text among the categories when it is not there yet. */
static tb_tree_item tb_host_list_category(tb_widget tree, tb_tree_item parent, const char *part)
{
    const tb_text name = tb_text_from_cstr(part);

    for (tb_tree_item child = tb_treeview_first_child(tree, parent); child != TB_TREE_ROOT;
         child = tb_treeview_next_sibling(tree, child))
    {
        if (tb_text_equal(tb_treeview_text(tree, child), name))
        {
            return child;
        }
    }
    return tb_treeview_insert(tree, parent, SIZE_MAX,
                              TB_TEMPORARY(tb_tree_item_desc, .text = part, .open = true));
}

/* A demo's item, under its category's parts. */
static tb_tree_item tb_host_list_insert(tb_widget tree, const tb_host_entry *entry)
{
    const char *const category = entry->category;
    const size_t length = tb_str_length(category);
    tb_tree_item parent = TB_TREE_ROOT;
    size_t start = 0;

    for (size_t at = 0; at <= length; at++)
    {
        if (at < length && category[at] != '/')
        {
            continue;
        }
        char part[TB_HOST_LIST_PART_CAPACITY] = {0};
        const size_t size = at - start < sizeof(part) - 1 ? at - start : sizeof(part) - 1;
        memcpy(part, category + start, size);
        if (size > 0)
        {
            parent = tb_host_list_category(tree, parent, part);
        }
        start = at + 1;
    }
    return tb_treeview_insert(tree, parent, SIZE_MAX,
                              TB_TEMPORARY(tb_tree_item_desc, .text = entry->title));
}

const tb_host_entry *tb_host_list_focused_entry(const tb_host_list *list)
{
    const tb_tree_item item = tb_treeview_focus_item(list->tree);

    for (size_t index = 0; index < list->count && item != TB_TREE_ROOT; index++)
    {
        if (list->items[index] == item)
        {
            return &list->entries[index];
        }
    }
    return NULL;
}

/* Enter, Space or Accept: open or close a category, or play a demo. */
static void tb_host_list_on_key(const tb_gui_event *event, void *user)
{
    tb_host_list *const list = (tb_host_list *)user;

    if (event->key != TB_KEY_ENTER && event->key != TB_KEY_SPACE)
    {
        return;
    }
    tb_gui_accept_event(event);
    const tb_host_entry *const entry = tb_host_list_focused_entry(list);
    if (entry != NULL)
    {
        list->chosen(list->user, entry);
        return;
    }
    const tb_tree_item item = tb_treeview_focus_item(list->tree);
    (void)tb_treeview_set_open(list->tree, item, !tb_treeview_is_open(list->tree, item));
}

static void tb_host_list_on_double_click(const tb_gui_event *event, void *user)
{
    tb_host_list *const list = (tb_host_list *)user;
    const tb_host_entry *const entry = tb_host_list_focused_entry(list);

    (void)event;
    if (entry != NULL)
    {
        list->chosen(list->user, entry);
    }
}

void tb_host_list_set_screen(tb_host_list *list, tb_widget screen)
{
    list->tree = tb_widget_find(screen, TB_HOST_LIST_PATH);
    list->last = TB_TREE_ROOT;
    if (!tb_widget_alive(list->tree))
    {
        return;
    }
    for (size_t at = 0; at < list->count; at++)
    {
        const size_t index = list->order[at];
        list->items[index] = tb_host_list_insert(list->tree, &list->entries[index]);
    }
    (void)tb_treeview_set_column_width(list->tree, TB_TREEVIEW_TREE_COLUMN, TB_HOST_LIST_WIDTH);
    (void)tb_bind(list->tree, TB_GUI_EVENT_KEY, tb_host_list_on_key, list);
    (void)tb_bind(list->tree, TB_GUI_EVENT_DOUBLE_CLICK, tb_host_list_on_double_click, list);
    if (list->count > 0)
    {
        (void)tb_treeview_set_focus_item(list->tree, list->items[list->order[0]]);
    }
}

tb_host_list *tb_host_list_create(const tb_host_list_desc *desc)
{
    tb_host_list *const list = (tb_host_list *)tb_calloc(1, sizeof(*list));
    const size_t slots = desc->count > 0 ? desc->count : 1;

    list->entries = desc->entries;
    list->count = desc->count;
    list->focused = desc->focused;
    list->chosen = desc->chosen;
    list->user = desc->user;
    list->categories = desc->categories;
    list->category_count = desc->category_count;
    list->items = (tb_tree_item *)tb_calloc(slots, sizeof(*list->items));
    list->order = (size_t *)tb_calloc(slots, sizeof(*list->order));
    /* An insertion sort: a home screen has tens of demos, not thousands. */
    for (size_t index = 0; index < desc->count; index++)
    {
        size_t at = index;
        while (at > 0 && tb_host_list_before(list, &desc->entries[index],
                                             &desc->entries[list->order[at - 1]]))
        {
            list->order[at] = list->order[at - 1];
            at--;
        }
        list->order[at] = index;
    }
    tb_host_list_set_screen(list, desc->screen);
    return list;
}

void tb_host_list_destroy(tb_host_list *list)
{
    if (list == NULL)
    {
        return;
    }
    tb_free(list->order);
    tb_free(list->items);
    tb_free(list);
}

void tb_host_list_update(tb_host_list *list)
{
    const tb_tree_item item = tb_treeview_focus_item(list->tree);

    if (item == list->last)
    {
        return;
    }
    list->last = item;
    const tb_host_entry *const entry = tb_host_list_focused_entry(list);
    if (entry != NULL)
    {
        list->focused(list->user, entry);
    }
}

tb_widget tb_host_list_tree(const tb_host_list *list)
{
    return list->tree;
}
