# The game loop

`game_loop.h` runs a game the way Unity and Godot do: a simulation that ticks
at a fixed rate, frames rendered between ticks as fast as the settings allow,
and settings applied whenever they change.

```c
tb_game_loop *const loop = tb_game_loop_create(&(tb_game_loop_options){
    .system = system, .window = window, .settings = &engine,
    .callbacks = {.tick = simulate, .frame = render, .context = game}});
tb_game_loop_run(loop);
tb_game_loop_destroy(loop);
```

## A frame

Each frame does the same five things, in order. Before them comes the `begin`
callback, where a program may wait: the input is read after it, and so is as
new as it can be ([low latency](renderer.md#low-latency)).

1. **Events.** The window's events go to the game's `event` callback, then to
   the loop: focus, minimizing, the close button, Escape, and the fullscreen
   shortcut.
2. **Settings.** Display settings that changed since the last frame
   reconfigure the window; frame limits and the tick rate take effect at once.
3. **Ticks.** The simulation runs as many fixed ticks as the time that passed
   is owed: `engine.tick_rate` a second, Unity's `FixedUpdate` and Godot's
   `_physics_process`. The same input gives the same game at any frame rate.
4. **The frame.** The `frame` callback renders, with `alpha`, how far time
   stands from the last tick toward the next, for drawing between them:
   Unity's `Update` and Godot's `_process`.
5. **Pacing.** The loop waits out `display.frame_limit`, or
   `display.background_frame_limit` while the window has no focus or is
   minimized. Waiting is exact to the clock, and a frame that ran late starts
   the count again instead of making the next frames rush.

Time is counted exactly: the loop owes the simulation nanoseconds times the
tick rate, so a tick of a sixtieth of a second, which is no whole number of
nanoseconds, never drifts.

## Input

The loop owns the game's [input](input.md), so that a game reads actions
and never devices. It makes one, of one player, with the engine's `ui`
actions on the player's stack at `TB_GAME_LOOP_UI_PRIORITY` (0) and the
`controls.*` settings followed, or takes the game's own (`input` in the
options), to which it adds nothing. `disable_input` makes a loop with none,
for a tool that reads the window's events itself; `tb_game_loop_input()`
gives the input, or NULL.

- **Events.** Every window event goes to the input, and then to the game's
  `event` callback, which still sees all of them; a game that takes Escape
  for its pause menu takes it from the loop, not from the input.
- **Gamepads.** With a window, the loop opens the platform's
  [gamepads](gamepad.md), or takes the game's (`gamepads`), polls them once
  a frame after the window's events, and gives the input each pad's state.
  `disable_gamepads` opens none; `tb_game_loop_gamepads()` gives them, or
  NULL. Where the platform has none, the loop says why once, on standard
  error, and the game plays on.
- **Ticks.** The loop ticks the input once before each of the game's ticks,
  with the tick's length, so the game's `tick` reads the actions of that
  tick: a key tapped between two ticks is seen once, at any frame rate. While
  the game is paused, the input goes on ticking at the tick rate in real
  time, unscaled, so that menus drawn over a frozen world still have their
  actions, and the game ticks not.
- **Focus.** The window losing the focus releases every key and button
  held, and stops every pad's rumble until the focus returns.
- **Settings.** `controls.gamepad.vibration` scales rumble, and
  `controls.gamepad.confirm_button` swaps south and east in the `ui` context
  ([Accept on the east button](input.md#the-ui-context)), each at the frame
  it changes. The input reads the other `controls.*` settings itself, at
  every tick.

### Players and pads

The [gamepad system](gamepad.md) says when a pad comes and goes and leaves
what to do about it to its caller. The loop is that caller for a game that
has no wish to be: it does with pads what a finished game is expected to do,
tells the game, and lets the game do otherwise.

- **A pad that comes is a player's.** Player 0 has the keyboard and the
  mouse, and the first pad. A pad plugged in later goes to the first player
  without one; with a single player, every pad is player 0's, so a Steam
  Deck's own controls and a pad plugged into it both play. Once every player
  has one, another pad is nobody's until a player's pad is unplugged.
- **A pad that comes back goes back.** A pad unplugged releases what it
  held and belongs to nobody. Its player, if they have no other pad, is
  given the next pad that comes, in any slot, before a player who never had
  one: a pad whose battery died is its player's again when it wakes, and so
  is the pad a player takes up in its place. Of two players who wait, the
  one whose pad it is goes first, by its name and IDs, then the one who has
  waited longest.
- **The game is told.** The loop's `gamepad` callback is called for every
  pad that comes and goes, real or [fake](#fake-pads), after the loop has
  done the above:

  ```c
  static void on_gamepad(void *context, const tb_game_gamepad_event *event)
  {
      /* event->type, ->slot, ->info (what the pad is, or was), ->player,
       * ->returned (it came back to a player who had lost one), and
       * ->in_use (the pad that went was the one its player was using). */
  }
  ```

- **The game decides otherwise.** It reassigns a pad with
  `tb_input_assign_device(input, TB_INPUT_DEVICE_GAMEPAD(slot), player)`, from
  the callback or at any time, and the loop keeps it so until the pad is
  unplugged. A game that wants none of this gives the loop its own gamepad
  system and input, or `disable_gamepads`, and reads the system's events
  itself.

### When a pad goes

A pad that is unplugged, or whose battery dies, while its player plays with
it, leaves a game running with nobody at the controls. Consoles require a
game to pause then, and players expect it. The loop does, while
`gameplay.pause_when_gamepad_disconnects` is on, as it is unless a game or a
player turns it off:

- The pad was **in use** if it was the device its player last gave a key
  from. A pad that goes while its player uses the keyboard, or another pad,
  pauses nothing.
- The loop then **awaits the player**: `tb_game_loop_paused()` is true and
  no tick runs, while frames go on, so that the game draws "Reconnect your
  controller" while `tb_game_loop_awaiting_player(loop, player)` says to.
- The wait ends when the player **presses** a button of any pad that is
  theirs, the one that came back among them, or a key of the keyboard if the
  keyboard is theirs. A pad that comes back does not end it by itself: it
  may not be in the player's hands yet.
- `tb_game_loop_set_awaiting_player(loop, player, false)` ends it for a
  player who has left, so that the others play on; with `true`, a game
  awaits a player for a reason of its own.
- A replayed recording awaits nobody.

The [host](demo.md) shows its pause menu instead, which the player resumes
from, and lets the loop's own wait go.

### Fake pads

`tb_game_loop_inject_gamepad(loop, slot, &state, &info)` gives
a slot a pad's state as if the gamepads had read it, for tests and
demonstrations: a connected state plugs a pad in, assigned as any pad is,
and one not connected unplugs it. `tb_game_loop_gamepad_info()` says what a
slot's pad is, real or fake.

### Prompts

`tb_game_loop_action_prompt(loop, player, context, action,
&prompt)` gives how to show the key a player presses for an action, for a
hint bar: of the keyboard and mouse, or of the pad the player used last,
labeled as its family labels it, with the keyboard's label in the active
layout.

**Replays.** `tb_input_record()` records the loop's input, tick by tick;
`tb_game_loop_replay(loop, recording)` replays it, one recorded tick for
each of the loop's input ticks, in place of the window's and the pads'
input, which the input does not see until the recording ends
(`tb_game_loop_replaying()`). A game started in the state of the recorded
one plays the same ticks, at any frame rate: a regression test of gameplay,
with `developer.frame_count` and a clock of the test's own. What a game does
in its frames, as its menus, follows the frames, and is not replayed tick
for tick.

## While the window is dragged

While the player drags the window's border or title bar, Windows and macOS
hold the thread in a loop of their own, and reading events does not return
until the drag ends. The loop sets itself as the window system's refresh
([Windows and displays](windows.md#live-resizing)), and runs frames from
inside the system's loop: the events queued, settings, the ticks due, the
frame at the window's new size, and pacing, as a frame between drags does.
The picture follows the drag, and the simulation goes on. Each frame the
renderer begins resizes its swap chain to the window and computes the display
policy's viewport for the new size ([The renderer](renderer.md)), so the
bars, the 3D view, the canvas and the interface keep their places.

A refresh that comes while the loop is running a frame, as a window the
settings reconfigure may send, runs no frame of its own. A minimized window
renders nothing: the renderer begins no frame while its window has no size.

## Long frames and pausing

A frame counts for at most `engine.max_frame_time` seconds. After a stall, a
breakpoint, or a dialog, the game carries on rather than racing through the
ticks it missed.

A paused game runs no ticks and its simulated time stands still, while frames
go on: the options menu draws over a frozen world. The game pauses with
`tb_game_loop_set_paused()`; the loop also pauses while the window has no
focus, when `gameplay.pause_when_unfocused` says to, and while it awaits a
player whose pad went, when `gameplay.pause_when_gamepad_disconnects` says
to ([when a pad goes](#when-a-pad-goes)). `developer.time_scale`
slows or speeds simulated time.

`tb_game_loop_paused()` says whether the loop is paused, for any of the
three reasons. `tb_game_loop_pause_requested()` says whether the game
itself asked, which is what a pause menu shows itself for: a loop paused
only because its window lost the focus was not asked, and a menu that
opened for it would still be open when the focus came back.
`tb_game_loop_focused()` says whether the window has the focus, at any
time, as `tb_game_time::focused` says it in a tick or a frame
(`game_loop.a_pause_the_game_asked_for_is_told_from_one_for_the_focus`).

## Quitting

The close button, Alt+F4, Command+Q, and Escape ask to quit.

| Build | What happens |
| --- | --- |
| Developer (`developer.quit_without_asking` on) | The game quits at once. |
| Release | The player is asked "Quit? Unsaved progress may be lost.", through the game's `confirm_quit` callback, or else the system's dialog. |

Where the system has no dialog, on Linux until the engine's interface draws
its own, the player confirms by asking a second time within three seconds;
the loop says so on standard error. A game that opens a pause menu on Escape
takes the key in its `event` callback, and the loop leaves it alone.

## Switching to fullscreen

Alt+Enter switches the window between windowed and borderless, as players
expect of a PC game; on a Mac the shortcut is Control+Command+F, the system's
own for fullscreen.

| Platform | Shortcut |
| --- | --- |
| Windows | Alt+Enter |
| Linux | Alt+Enter |
| macOS | Control+Command+F |

The loop does not change the window itself: it sets `display.window_mode` at
the runtime layer, from windowed to borderless, or from borderless or
fullscreen to windowed, and the next frame applies the setting as it applies
any change of it. An options menu showing the setting shows the switch. The
loop never writes the player's settings file; a game that saves its settings
saves the runtime layer with the rest, as for any change in its options menu.

Leaving windowed mode, the loop remembers the window's size, which the player
may have dragged, and a window it returns to takes that size again. The size
lasts for the session only, and is forgotten once `display.window_width` or
`display.window_height` changes. Where the window is placed is not
remembered.

A game takes the shortcut for itself in its `event` callback, or turns it
off with `disable_fullscreen_shortcut` in the loop's options: an editor that
binds Alt+Enter to something else, for one. `tb_game_loop_is_fullscreen_shortcut()`
says which key a platform uses.

## Without a window

A loop with no window runs the same, for a dedicated server, a replay, or a
test, and handles the events `tb_game_loop_inject()` gives it.

## Timing of the game's own

Each part of the loop's timing is an option of `tb_game_loop_options` that
replaces the loop's own, one at a time, with the others left as they were:

| Option | Replaces | For |
| --- | --- | --- |
| `clock` | The platform's clock and its wait | A test or a replay, which counts ticks and frames exactly and runs faster than real time |
| `tick_rate` | The `engine.tick_rate` setting | A game whose simulation has a rate of its own, whatever a settings file says |
| `max_frame_seconds` | The `engine.max_frame_time` setting | A game that counts a long frame for more, or for less |
| `disable_pacing` | The wait `display.frame_limit` asks for | A program that steps the loop from a loop of its own, and waits where it likes |

The application runner passes each through from its description
(`tb_app_desc::clock`, `tick_rate`, `max_frame_seconds`, `no_pacing`, `prompt_events`;
[applications](applications.md#the-escape-hatches)), with the input and
the gamepads the loop already took. `tests/game/game_loop_test.c` replaces
each by itself: `game_loop.a_tick_rate_of_the_games_own_replaces_the_settings`,
`game_loop.a_longest_frame_of_the_games_own_replaces_the_settings` and
`game_loop.a_game_that_paces_itself_is_never_made_to_wait`.

`developer.frame_count` stops the loop after that many frames, the escape
hatch for running a game for a fixed number of frames in tests and CI.

## A first-person controller

`badger/first_person.h` is a camera that flies (noclip), as Unreal's spectator
pawn does, for a first-person game or a tool's viewport. The mouse turns it at
once, as each event comes; a tick's intent (move, rise, sprint, and a stick's
look) moves it at the loop's fixed ticks; and each frame draws its eye between
the last two ticks, at the loop's `alpha`. `tb_first_person_event()` asks the
game to capture the mouse on a click and to free it on Escape, which then does
not quit. Its look follows `controls.mouse.sensitivity` and
`controls.mouse.invert_y`, read at each event, and
`tb_first_person_vertical_fov()` turns `graphics.field_of_view`, horizontal
degrees at 16:9, into the camera's vertical field of view.

## The studio

`badger` opens a window as the display settings say and runs the loop: the
scene a demo plays ticks at its fixed rate, and each frame draws it between
them ([the studio](demo.md)). `badger --frames=30` runs thirty frames and
exits, and `badger selftest` checks, without a window, that badger starts
against its runtime, which the packaged exports run.

## Known gaps

- The game runs on the window system's thread. A frame that takes long
  makes a drag of the window feel heavy, as it makes the game feel heavy;
  running the game on a thread of its own, with the window's thread
  forwarding events, would part them (#210).
- Vsync waits for a renderer's swap chain.
