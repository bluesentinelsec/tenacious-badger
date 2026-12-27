# A game's menus

[`badger/game_menus.h`](../include/badger/game_menus.h) gives a game the
menus every game has: a main menu, a pause menu, the options, lists of
saves to load and to save in, the prompt for a gamepad that went, and the
fades between them. They are worked by a controller, the keys and the mouse
alike. A game's developer writes none of it.

It has two layers, and a game chooses between them screen by screen.

- **The primitive layer** is what the screens are made of, each usable
  alone: [layout files](gui.md#layout-files) of the retained GUI
  (`tb_gui_load()`), commands by name (`tb_gui_register_command()`), message
  dialogs (`tb_gui_message_box()`), the options over the settings
  ([`badger/options_menu.h`](../include/badger/options_menu.h)), the
  [loop](game-loop.md)'s pause and its awaited player, a
  [save store](saves.md)'s list, a [sound](audio.md) played, and a
  [fade](../include/badger/fade.h). The engine's own layouts are text a game
  loads by itself: `tb_game_menus_layout()`, `tb_options_menu_layout()`.
- **The productivity layer** is `tb_game_menus`, built from those public
  functions and nothing else: one object that does unasked what a finished
  game's menus do, and tells its caller what it did.

Nothing here is needed by a program that is not a game, and nothing else in
the library makes one of these screens.

## The menus in three calls

```c
static tb_fade_transition fade = TB_FADE_TRANSITION_INIT;
tb_game_menus *menus = NULL;

tb_game_menus_create(&(tb_game_menus_desc){.gui = gui,
                                           .settings = settings,
                                           .engine = &engine,
                                           .loop = loop,
                                           .saves = saves,
                                           .audio = audio,
                                           .move_sound = "sounds/move.wav",
                                           .choose_sound = "sounds/choose.wav",
                                           .fade = &fade,
                                           .fade_seconds = TB_FADE_DEFAULT_SECONDS,
                                           .callbacks = {.new_game = start_the_game,
                                                         .load = load_a_slot,
                                                         .save = save_a_slot,
                                                         .user = game}},
                     &menus, NULL);                                    /* 1 */
tb_game_menus_show(menus, TB_GAME_MENUS_MAIN);                         /* 2 */

/* each frame, before or after tb_gui_update() */
tb_game_menus_update(menus, time->frame_seconds);                      /* 3 */
/* and, where the frame is drawn, over the GUI */
tb_canvas_set_layer(renderer, 1000);
tb_fade_draw(&fade.fade, renderer, NULL);
```

| Task | Calls | Which |
| --- | --- | --- |
| Make a game's menus | 1 | `tb_game_menus_create` |
| Make them on the application runner | 1 | `tb_game_menus_create_for_app` |
| Show the main menu | 1 | `tb_game_menus_show` |
| Do a frame's work | 1 | `tb_game_menus_update` |
| The options screen alone | 3 | `tb_options_menu_create`, `tb_gui_load` of `tb_options_menu_layout()`, `tb_options_menu_set_screen` |

A game on a loop of its own returns `tb_game_menus_takes_event()` from the
loop's `event` callback, so that Escape opens the pause menu and the loop
does not ask to quit by it. The application runner never quits by Escape,
and needs no such call.

## Made from what it is given

Only the GUI is required. Each other dependency is a field of
`tb_game_menus_desc` that may be `NULL`. What needs it is then left out,
and the report (`tb_game_menus_report`) says so: which screens were made,
which items can be chosen, and a sentence for a log.

| Without | Left out |
| --- | --- |
| The settings | The options screen, and the Options items |
| A game loop | The loop's pause, the reconnect prompt, the pause menu opening by itself, and Quit unless the game gives `quit` |
| Saves, or the game's `load` | Continue, Load |
| Saves, or the game's `save` | Save |
| An audio facade, or a sound's path | The sounds |
| A fade, or its seconds | The fades: screens change at once |

The saves are a `tb_save_games`, or a `tb_save_store` for a game that keeps
its saves without documents. The menus only list them: loading and saving
are the game's `load` and `save`, since only the game knows its state.

## What the menus do

- **The main menu.** New game, Continue, Load, Options and Quit. Continue
  shows while a save can be read (`tb_save_games_continue()`). Quit asks
  first, and so does Back at the main menu.
- **The pause menu.** Resume, Options, Save, Return to title and Quit to
  desktop; the last two ask first. It opens on the loop's `ui_menu` action
  (Escape, a gamepad's Start) while no screen shows, and pauses the loop;
  Resume, Back and the same action close it, and the loop plays on. A loop
  the game had paused itself stays paused. `tb_game_menus_set_pause_allowed()`
  turns the opening off for a cutscene.
- **The options.** The engine's own screen over the options menu: tabs of
  display, graphics, audio, controls and interface settings; Defaults,
  Revert and Apply; Back, which asks about changes not applied. The
  controls list the bindings of the game's own contexts, each rebound by
  choosing it and pressing a key. Ray tracing, upscalers, frame generation,
  low latency and high dynamic range offer only [what can run](#what-the-machine-can-do).
- **Loading.** The store's slots, the newest first, each with its
  description and when it was written, in UTC; a save that cannot be read
  is marked. A load that fails says why, in the result's words and the
  game's, and offers the save before it where the slot has a backup.
- **Saving.** The save slots, `slot-1` to `slot-N`, in their order; an
  empty one says so. Saving over a save asks. A save that fails says why,
  and the list stays.
- **The reconnect prompt.** While the loop awaits a player whose gamepad
  went (`tb_game_loop_awaiting_player()`), a prompt over everything names
  the player and what to press. Nothing under it is chosen meanwhile. It
  goes when the player is back, and the button that brought them back
  chooses nothing.
- **Fades.** A screen gives way to another through the fade: out, the
  change while the frame is covered, and in. The game's `new_game`, `load`
  and `return_to_title` are called while the frame is covered, so a level
  that loads is not seen loading. The pause menu opens and closes at once,
  over the game it pauses. While a fade is on its way out the menus are
  busy (`tb_game_menus_busy()`), and take no choice.
- **Input.** The first item has the focus when a screen opens, and the
  focus is shown at once, for a player with a controller. The focus returns
  where it was when the options or a list closes. Back goes back. The GUI
  is walked by player 0's `ui` actions (`tb_gui_use_input()`). While a
  screen shows, the `ui` context is over the game's own contexts on every
  player's stack; it goes back under once the menus have closed and the
  keys that worked them are let go, so that the press that chose New game
  is not also the game's jump.
- **Sound.** One sound when the focus moves and one when an item is chosen,
  in the interface's category, whose volume the settings have. A screen
  that opens makes none. A sound that cannot be played is said once, by
  `trace`, and not tried again.

## Every opinion is replaced alone

Each row is one field or one call, and leaves every other default as it
was. A test replaces each alone.

| To replace | Give | Test |
| --- | --- | --- |
| A screen's layout | A path in `layouts`, and the VFS in `files` | `game_menus.replace_a_layout_with_a_file_and_keep_the_commands` |
| A screen, whole | A widget, to `tb_game_menus_set_screen_widget()` | `game_menus.replace_a_screen_with_one_built_in_code_and_handed_over` |
| An item | `hidden[item] = true` | `game_menus.replace_an_item_with_nothing_and_the_rest_close_up` |
| A question | `unasked[question] = true` | `game_menus.replace_a_question_with_none_and_the_others_are_still_asked` |
| A choice | A function in `callbacks` | `game_menus.replace_quit_with_the_games_own_and_the_loop_is_not_quit` |
| A string | An entry of `strings`, by `tb_game_menus_string` | `game_menus.replace_the_strings_for_another_language_one_at_a_time` |
| Any widget's text | An entry of `texts`, by its path | the same |
| A slot's line | `callbacks.slot_text` | `game_menus.replace_a_slots_line_and_the_overwrite_question` |
| The input's part | `leave_input = true` | `game_menus.a_game_that_keeps_its_input_shows_the_pause_menu_itself` |
| Sizes for a design resolution | A theme in `theme` | |

The strings table is indexed by `tb_game_menus_string`; an entry that is
`NULL`, and one past the table's count, is the engine's own
(`tb_game_menus_default_string()`). Why a save or a load failed is a string
too, one for each result of the save store:
`TB_GAME_MENUS_TEXT_OF_SAVE_RESULT(TB_SAVE_DAMAGED)` is the entry for a
damaged save. `tb_game_menus_set_strings()` gives another table while the
menus run, as a game does when its player changes the language.

To add an item of the game's own, give a `tb_game_menus_custom_item`: its
menu, its widget's name, its title, and the function called when it is
chosen. Its `order` places it among the screen's own, which are at 10, 20,
30, 40 and 50; with none it goes above the way out. A layout of the game's
that has a button of the item's name has that button used; otherwise one is
made.

The look is the GUI's [look and appearance](gui.md). The menus add no color
and no font.

## A layout of the game's own

A layout file names the menus' commands, and its widgets are found by
their paths under the screen. A screen without one of them goes without it.
The file's root has a `grid`, as every widget a file shows has.

| Screen | Commands | Widgets the menus know |
| --- | --- | --- |
| Main | `menu_new_game`, `menu_continue`, `menu_load`, `menu_options`, `menu_quit` | `panel/title`; `panel/items` and in it `new_game`, `continue`, `load`, `options`, `quit` |
| Pause | `menu_resume`, `menu_options`, `menu_save`, `menu_return_to_title`, `menu_quit` | `panel/title`; `panel/items` and in it `resume`, `options`, `save`, `return_to_title`, `quit` |
| Options | `apply_options`, `revert_options`, `default_options`, `switch_renderer`, `back_options` | `panel/title`; `panel/tabs/display/monitor`; `panel/tabs/graphics/` and in it `preset` with its `preset_label`, `switch_renderer`, `note`, `ray_reconstruction`, `hdr`, and `lighting`, `upscaler`, `frame_generation` and `low_latency`, each with its `_label`; `panel/tabs/controls/bindings` and `bindings_heading`; `panel/bar/status`, `defaults`, `revert`, `apply`, `back` |
| Load, Save | `menu_back` | `panel/title`; `panel/slots`, filled with a button for each slot, named by its slot; `panel/empty`; `panel/back` |
| Reconnect | | `panel/title`; `panel/text` |

The text of the widgets the menus know is the strings table's, whatever the
file says, so that one table translates every layout. The items of a menu
are given the rows of their grid in order, the hidden ones left out, so a
layout need not know which items a game turned off.

With `watch`, a screen's file is loaded again whenever it changes
(`tb_gui_watch()`), and the screen stays shown. `tb_game_menus_reload()`
does the same when asked. A file that is wrong leaves the screen as it was,
and the error says where.

### Graphics presets

The Graphics tab's `preset` list is one choice for many settings: a line for each
[graphics preset](settings.md#graphics), and one more, "Custom", for settings that
are none of them. Choosing a preset changes the settings it is, and they wait for
Apply as any row does; changing one of them by hand makes the list say custom, and
changing it back names the preset again. The rate is fitted to the display chosen
in `monitor`.

A layout file gives the list its lines and an integer variable named `preset`,
bound to no setting. A game with presets of its own gives them in
`tb_options_menu_desc::presets`, and a line for each in its file.

### What the machine can do

The Graphics tab's lists of ray tracing, upscalers, frame generation and low
latency are filled from the renderer: a choice that cannot run here is left
out, and a list with nothing to choose is hidden with its label. The choice
that is set stays in its list even where it cannot run, as with settings
brought from another machine, and `note` says why it does not. The lists are
filled again when the renderer moves to another backend. How many frames can be
generated is known only once a generator has run, so until then `2×` and
`Automatic` are offered.

A layout file gives each of them the text of every choice of its setting, in
the setting's order, and two variables:

```json
{"name": "upscaler", "type": "int", "setting": "graphics.upscaler", "deferred": true},
{"name": "upscaler_position", "type": "int"}
```

The combobox's `variable` is `upscaler_position`, the line it shows; the menu
keeps it and the setting's choice together. A combobox bound to `upscaler`
itself would take a line's number for a choice, so a file with the lists of an
earlier version needs the second variable.

## An application on the runner

```c
static bool start(tb_app *app, void *user)
{
    game *const state = user;
    return tb_game_menus_create_for_app(app, &(tb_game_menus_desc){.saves = state->saves},
                                        &state->menus, NULL) == TB_GAME_MENUS_OK &&
           tb_game_menus_show(state->menus, TB_GAME_MENUS_MAIN) == TB_GAME_MENUS_OK;
}

static void frame(tb_app *app, const tb_game_time *time, void *user)
{
    tb_game_menus_update(((game *)user)->menus, time->frame_seconds);
}
```

`tb_game_menus_create_for_app()` takes the GUI, the game loop and the
settings the [runner](applications.md) opened, where the description gives
none, and Quit stops the run (`tb_app_quit()`). Sound and saves are the
description's. It lives in a source of its own, so that a program without
the runner carries none of it.

## The options screen alone

The options are usable with a GUI and the settings and nothing else: no
loop, no saves, no sound, and no other menu.

```c
tb_gui_set_settings(gui, settings);
tb_options_menu *const options = tb_options_menu_create(
    gui, &(tb_options_menu_desc){.settings = settings, .engine = &engine, .closed = on_closed});
size_t length = 0;
const char *const layout = tb_options_menu_layout(&length);
tb_widget screen = TB_WIDGET_NONE;
tb_gui_load(tb_gui_root(gui), layout, length, "options.json", &screen, NULL);
tb_options_menu_set_screen(options, screen);
```

The menu is made before its layout is loaded, since the layout names the
menu's commands. Its text is a table too (`tb_options_menu_strings`). Given
an input, its Controls tab lists the bindings of the game's contexts:
choosing a row listens for a key of the row's kind of device
(`tb_input_listen()`) and binds it at once (`tb_input_rebind()`); a key
another mapping of the context has is swapped with it; Escape or a
gamepad's Start keeps the key it had; and a button puts every binding back.
The menu tells the game (`rebound`), which saves the bindings
(`tb_input_save_bindings()`).

## What fails, and how it is said

| What | How it is said |
| --- | --- |
| A description that is wrong | `TB_GAME_MENUS_INVALID`, and the report's message says what |
| A layout that cannot be read or built | `TB_GAME_MENUS_LAYOUT_FAILED`; the report's `layout_error` says where and why; nothing is left in the GUI |
| A screen or an item that was left out | `TB_GAME_MENUS_UNAVAILABLE` |
| A call during a change of screen | `TB_GAME_MENUS_BUSY` |
| A load or a save that failed | A dialog, with the result's name and the game's reason; `trace` is told |
| A sound that cannot be played | `trace` is told, once |

`tb_game_menus_result_name()` names a result.

## Threading

Every function that takes a `tb_game_menus` is stage-owned: called on the
thread that runs the GUI, which is the loop's. The menus' callbacks are
called on it.

## Tests

`game_menus.*` in `tb_tests`, with no window and no GPU: the GUI over a
font of the test data, a game loop on a clock that moves by frames, a fake
gamepad, a save store in memory, and an audio facade opened offline. No
case opens an audio device. `game_menus.a_whole_game_is_played_through_its_menus_by_a_gamepad`
plays the whole flow. `menus_options.*` are the options menu's own.
