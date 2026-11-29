/* The home screen's demos: a button for each, titled with its category. */
#include "demo_home.h"

#include "badger/fmt.h"
#include "badger/memory.h"

/* Bytes of a button's text. */
#define DEMO_HOME_TEXT_CAPACITY 256

/* Units between the buttons. */
#define DEMO_HOME_GAP 12.0f

/* What a demo's button is told of: which demo. */
typedef struct demo_home_choice
{
    demo_home *home;
    const demo_entry *entry;
} demo_home_choice;

struct demo_home
{
    const demo_entry *entries;
    size_t count;
    demo_home_choice *choices;
    demo_home_chosen *chosen;
    void *user;
};

static void demo_home_on_choose(const tb_gui_event *event, void *user)
{
    const demo_home_choice *const choice = user;

    (void)event;
    choice->home->chosen(choice->home->user, choice->entry);
}

void demo_home_set_screen(demo_home *home, tb_widget screen)
{
    const tb_widget demos = tb_widget_find(screen, DEMO_HOME_DEMOS_PATH);

    if (!tb_widget_alive(demos))
    {
        return;
    }
    (void)tb_grid_column_configure(demos, 0, &(tb_grid_track){.weight = 1.0f});
    for (size_t index = 0; index < home->count; index++)
    {
        const demo_entry *const entry = &home->entries[index];
        char text[DEMO_HOME_TEXT_CAPACITY] = {0};
        (void)tb_fmt_buffer(text, sizeof(text), "%s  -  %s", entry->title, entry->category);
        const tb_widget button = tb_button(demos, &(tb_button_desc){.text = text,
                                                                    .command = demo_home_on_choose,
                                                                    .user = &home->choices[index]});
        tb_widget_set_name(button, entry->name);
        (void)tb_grid(button, &(tb_grid_options){.row = (int32_t)index,
                                                 .sticky = TB_STICKY_E | TB_STICKY_W,
                                                 .pady = {0.0f, DEMO_HOME_GAP}});
    }
}

demo_home *demo_home_create(tb_widget screen, const demo_entry *entries, size_t count,
                            demo_home_chosen *chosen, void *user)
{
    demo_home *const home = tb_calloc(1, sizeof(*home));

    home->entries = entries;
    home->count = count;
    home->chosen = chosen;
    home->user = user;
    home->choices = tb_calloc(count > 0 ? count : 1, sizeof(*home->choices));
    for (size_t index = 0; index < count; index++)
    {
        home->choices[index] = (demo_home_choice){home, &entries[index]};
    }
    demo_home_set_screen(home, screen);
    return home;
}

void demo_home_destroy(demo_home *home)
{
    if (home == NULL)
    {
        return;
    }
    tb_free(home->choices);
    tb_free(home);
}
