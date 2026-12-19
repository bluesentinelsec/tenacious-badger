# The 2D kit

What a 2D game needs from the library to draw, move and collide: a camera,
collision queries, a frame's fade, and, in the pages of their own modules,
[images and sprites that play](media.md#an-image-in-three-calls),
[actions in two calls and recordings in files](input.md#an-action-in-two-calls).
It is **domain productivity** ([AGENTS.md](../AGENTS.md), principle 14):
what shipping 2D games teaches, done once, so that a game's developer
writes the game's rules. None of it is needed by a program that is not a
game, and each part stands on a primitive anyone may use.

| Header | Holds | Its page |
| --- | --- | --- |
| `badger/camera2d.h` | A camera as a value; following, clamping, snapping to pixels, shaking | [The camera](#the-camera) |
| `badger/collision2d.h` | Overlap, contact, rays and sweeps of shapes; a grid of tiles; a broad phase; move and slide | [Collision queries](#collision-queries) |
| `badger/fade.h` | A frame's fade, and a transition between scenes | [A frame's fade](#a-frames-fade) |
| `badger/canvas.h` | `tb_image_load()`, sprite sheets with their images, a sheet's frame drawn | [Media](media.md#an-image-in-three-calls) |
| `badger/sprite.h` | `tb_sprite_player`: an animation's time | [Media](media.md#sprites-that-play) |
| `badger/input.h` | `tb_input_map_action()`, recordings in files | [Input](input.md#an-action-in-two-calls) |

**The two layers** (principle 10) are the same everywhere in it. The
primitive layer is plain values and pure functions: a camera, a shape, a
fade, each a structure the caller keeps wherever it likes, with functions
that answer one question and decide nothing. The productivity layer is
functions over those values that do what a finished game does, each called
or left out by itself, and each written with the public primitives alone.
Nothing here is an object the library owns, nothing registers itself, and
nothing needs the game loop, the application runner, a scene or a window:
the whole kit is tested with none of them.

**Time is the caller's.** Every function that moves takes the seconds that
passed, and gives the same result however those seconds are divided: the
same at 30 frames a second and at 240, and under a fixed tick. Nothing
reads a clock.

**It is deterministic.** The same inputs give the same floats on one
build: what a [replay](input.md#a-recording-in-a-file) needs. Nothing draws
randomness from anywhere but a seed the caller gives.

## The camera

A `tb_camera2d` is a plain value:

| Field | Meaning |
| --- | --- |
| `position` | The point of the world shown at the middle of the viewport |
| `zoom` | Units of the screen a unit of the world is drawn; 0 is 1 |
| `rotation` | Radians the camera is turned, clockwise on the screen |
| `viewport` | The rectangle of the screen it shows the world in: the whole design for one camera, half each for two players |
| `offset` | Where `position` is shown, from the viewport's middle: a shake's offset, a look ahead |

The **screen** is the units of the canvas view the camera is drawn over,
its base view: the app's design units ([display](display.md)), a game's
own resolution, or pixels.

```c
tb_camera2d camera = {.zoom = 2.0f, .viewport = {0, 0, 320, 180}};

const tb_viewport viewport = tb_renderer_viewport(renderer);
const tb_canvas_view design = tb_canvas_view_viewport(&viewport);
const tb_canvas_view world = tb_camera2d_view(&camera, &design);
tb_canvas_set_view(renderer, &world);
/* everything drawn now is in the world's units, clipped to the camera's viewport */
```

### The primitive layer

| Function | What it gives |
| --- | --- |
| `tb_camera2d_to_screen()` | Where a point of the world is on the screen |
| `tb_camera2d_to_world()` | The point of the world at a point of the screen: what the mouse points at |
| `tb_camera2d_view()` | The canvas view that draws the world through the camera |
| `tb_camera2d_sprite()` | A sprite of the world placed as a turned camera sees it |
| `tb_camera2d_bounds()` | The rectangle of the world the camera shows: what to draw |

**A canvas view does not turn.** `tb_camera2d_view()` is the view of the
camera with its rotation left out, which is the whole of it for a camera
that is not turned. A camera that turns draws its sprites one by one in
the base view, through `tb_camera2d_sprite()`; shapes and text drawn in
that view stay upright (#699).

### The productivity layer

Each is a function a game calls or does not; none knows of the others, and
each changes only the camera's public fields, as a helper of the game's
own would.

| Function | What a game gets |
| --- | --- |
| `tb_camera2d_follow()` | The camera goes to the nearest place that has the target inside a **dead zone**, closing half the distance every **half life**: a character turns around without the screen lurching, and the camera moves the same over a second at any frame rate. A zeroed description is on the target at once |
| `tb_camera2d_clamp()` | What the camera shows stays inside a level; a level smaller than the view is centered |
| `tb_camera2d_snapped()` | A copy of the camera on whole pixels, to draw pixel art with: the camera given keeps the fractions a smooth follow needs |
| `tb_camera2d_shake` | An offset that jitters and dies away, a function of its **seed** and its time alone: the same shake at any frame rate, and the same in a replay |

```c
/* each tick */
tb_camera2d_follow(&camera, hero_middle,
                   &(tb_camera2d_follow_desc){.dead_zone = {48, 32}, .half_life = 0.1},
                   tick_seconds);
tb_camera2d_clamp(&camera, level_bounds);
tb_camera2d_shake_advance(&shake, tick_seconds);

/* each frame */
tb_camera2d shown = camera;
shown.offset = tb_camera2d_shake_offset(&shake);
shown = tb_camera2d_snapped(&shown, design.scale);
const tb_canvas_view world = tb_camera2d_view(&shown, &design);
```

A shake's seed comes from the game's own seeded source ([random](random.md))
or a number of its simulation, such as the tick's, never from a clock: a
replay then shakes the same.

## Collision queries

`badger/collision2d.h` answers questions about shapes. It holds **queries
only**: there are no bodies, no world that owns objects and no solver. A
caller keeps its objects however it likes, asks with plain values, and
decides what an answer means. Whether the library ever grows a rigid-body
solver is an [open question](../AGENTS.md#open-questions) this does not
decide.

**Shapes** are a box aligned with the axes (`tb_aabb2d`), a circle, a
capsule (a segment with a radius) and a convex polygon; a `tb_shape2d`
holds any one, so one function tests every pair.

| Question | Function | Answer |
| --- | --- | --- |
| Do two boxes overlap? | `tb_aabb2d_overlaps()` | Yes or no; touching overlaps |
| Do two shapes overlap? | `tb_shape2d_overlaps()` | Yes or no |
| How do they overlap? | `tb_shape2d_contact()` | A `tb_contact2d`: the normal from the first to the second, the depth, and a point: the shortest move that parts them |
| Where does a ray meet a shape? | `tb_shape2d_raycast()` | How far along, the point and the normal; a segment is a ray cast as far as 1 |
| When does a moving box meet a box? | `tb_aabb2d_sweep()` | The share of the motion made at impact, and the face met |
| Is a polygon convex? | `tb_polygon2d_is_convex()` | For a polygon from a file, since the queries do not check |

**A sweep and a box that rests.** Boxes that touch do not meet while the
motion goes along the edge they share or away from it, so a box resting on
a floor slides along it; they meet at 0 when the motion goes into the
edge. A box that overlaps its target before it moves is held only from
going farther in: it is never stuck on its way out.

### A grid of tiles

A `tb_tiles2d` describes a grid the caller owns: an origin, a cell's size,
columns and rows, and either a byte for each cell or a function asked for
one, for tiles kept in a form of the game's own. A cell is empty, solid
(`TB_TILE2D_SOLID`), or one-way (`TB_TILE2D_ONE_WAY`): a platform landed on
from above and passed every other way.

| Query | Function |
| --- | --- |
| The solid cells a box shares area with | `tb_tiles2d_query()` |
| Where a ray first meets a solid cell, stepping only through the cells it crosses | `tb_tiles2d_raycast()` |
| Where a moving box first meets a cell, looking only at the cells its motion passes | `tb_tiles2d_sweep()` |

**Seams do not catch.** A face between two solid cells is inside the wall,
and a sweep never meets it: a box sliding along a floor of tiles does not
stop at the line between two of them, which is the bug every tile game has
once.

Slopes are not in it (#700).

### A broad phase

`tb_broadphase2d` finds which boxes are near which without testing every
one against every other: a uniform grid, hashed, so the boxes may be
anywhere. A caller clears it, puts its boxes in by a number of its own,
and asks for the boxes of a region (`tb_broadphase2d_query()`) or for every
pair that overlaps (`tb_broadphase2d_pairs()`), which a narrow phase then
tests exactly with `tb_shape2d_contact()`. It holds numbers and boxes,
never objects, and allocates only when it holds more than it ever has. The
same boxes put in the same order give the same pairs in the same order.

### Move and slide

The productivity layer of collision is one function,
`tb_move_and_slide2d()`: the step of a kinematic character, as Godot's
`move_and_slide` makes it. It moves a box as far as it goes through a grid
of tiles and a set of boxes, stops it exactly against what it meets, takes
from its motion the part that goes into it, and goes on with the rest. It
is built from `tb_aabb2d_sweep()` and `tb_tiles2d_sweep()` and nothing
else, keeps nothing between calls, and allocates nothing.

```c
velocity.y += gravity * tick_seconds;
tb_move_and_slide2d_result moved = {0};
tb_move_and_slide2d(&(tb_move_and_slide2d_desc){.position = position,
                                                .size = size,
                                                .motion = tb_vec2_scale(velocity, tick_seconds),
                                                .tiles = &tiles,
                                                .boxes = doors,
                                                .box_count = door_count},
                    &moved);
position = moved.position;
if (moved.on_floor || moved.on_ceiling)
{
    velocity.y = 0.0f;
}
if (moved.on_wall)
{
    velocity.x = 0.0f;
}
```

What it leaves to the game, as every opinion it does not hold: gravity,
jumping, and what a velocity becomes after a hit. What it reports: where
the box ended, whether it met a floor, a ceiling or a wall, and each thing
it met. A game that needs another step (a ball that bounces, a character
on slopes) writes it with the two sweeps, which is all this does.

## A frame's fade

A `tb_fade` (`badger/fade.h`) is how far a color covers what is under it,
on its way from one cover to another: a plain value with a color, a time
and an ease.

| Function | What it does |
| --- | --- |
| `tb_fade_start()` | Fades from how far it covers now to another cover, over a time: a fade begun while another is under way never jumps |
| `tb_fade_advance()` | Moves it on by the seconds given |
| `tb_fade_cover()`, `tb_fade_done()` | How far it covers, from 0 to 1, and whether it has arrived |
| `tb_fade_covered()` | Whether it covers everything: the moment to swap what is under it |
| `tb_fade_color()` | The color to draw it with now, for a caller that draws it itself |
| `tb_fade_draw()` | Draws it through the canvas, over the whole frame or over a viewport, on the current layer |

The eases are smooth (the default), linear and cubic; a fade's `curve`,
when set, is a function of the caller's asked in their place.

**A transition** is the productivity layer: fade out, call back to swap,
fade in.

```c
static tb_fade_transition transition = TB_FADE_TRANSITION_INIT;

/* when the level is won */
tb_fade_transition_start(&transition, &(tb_fade_transition_desc){
    .out_seconds = TB_FADE_DEFAULT_SECONDS,
    .in_seconds = TB_FADE_DEFAULT_SECONDS,
    .swap = load_next_level,
    .user = game});

/* each frame */
tb_fade_transition_advance(&transition, frame_seconds);
draw_the_level(game);
tb_canvas_set_layer(renderer, 1000);
tb_fade_draw(&transition.fade, renderer, NULL);
```

What it does unasked, as a change of scene is expected to: the swap is
called once, only when the frame is covered whole; the frame after the
swap is still covered, so what was swapped in is first seen through the
fade in; and the time the swap took, a level's load, is not counted
against the fade in. A game that wants otherwise holds a `tb_fade` and
writes its own three lines.

The [host](demo.md) fades between its scenes with the same `tb_fade`.

## From primitives to the kit

The same sprite, a running character's frame, drawn both ways. Both are
supported, and a game may use one for most of its sprites and the other
for one of them.

**From primitives.** The game keeps the animation's time, finds the step
and the frame, and places the frame's rectangle by its trimming and its
pivot:

```c
/* once: the sheet's file, then its image */
tb_sprite_sheet *const sheet = tb_sprite_sheet_create(NULL);
tb_sprite_sheet_load_file(sheet, vfs, "art/hero.sprites.json", NULL);
tb_bitmap *bitmap = NULL;
tb_bitmap_load(vfs, "art/hero.png", NULL, NULL, &bitmap, NULL);
tb_bitmap_info info = {0};
tb_bitmap_info_of(bitmap, &info);
tb_image *const image = tb_image_create(
    renderer,
    &(tb_image_desc){.width = info.width, .height = info.height, .filter = TB_IMAGE_NEAREST},
    tb_bitmap_const_pixels(bitmap), info.size);
tb_bitmap_destroy(bitmap);
const tb_sprite_animation *const run =
    tb_sprite_sheet_animation(sheet, tb_sprite_sheet_find_animation(sheet, "run"));

/* each tick: the game's own clock for the animation */
run_ms += (uint64_t)(tick_seconds * 1000.0);

/* each frame */
const size_t step = tb_sprite_animation_step_at(run, run_ms);
const tb_sprite_frame *const frame = tb_sprite_sheet_frame(sheet, run->steps[step].frame);
const float width = (float)frame->rect.width;
const float height = (float)frame->rect.height;
tb_canvas_draw_sprite(renderer, &(tb_canvas_sprite){
    .image = image,
    .source = {frame->rect.x, frame->rect.y, frame->rect.width, frame->rect.height},
    .position = feet,
    /* mirrored about the pivot: the far edge of the trimmed pixels is the near one */
    .size = {facing_left ? -width : width, height},
    .pivot = {facing_left ? ((float)frame->offset_x + width - frame->pivot_x) / width
                          : (frame->pivot_x - (float)frame->offset_x) / width,
              (frame->pivot_y - (float)frame->offset_y) / height},
    .tint = {1, 1, 1, 1}});
```

**With the kit.** The same image, the same frame and the same quad:

```c
/* once */
tb_sprite_sheet *sheet = NULL;
tb_image *image = NULL;
tb_image_load_sheet(renderer, vfs, "art/hero.sprites.json",
                    &(tb_image_load_options){.filter = TB_IMAGE_NEAREST}, &sheet, &image, NULL);
tb_sprite_player player = TB_SPRITE_PLAYER_INIT;

/* each tick */
tb_sprite_player_play(&player, sheet, "run");
tb_sprite_player_advance(&player, tick_seconds, NULL);

/* each frame */
tb_canvas_draw_sprite_frame(renderer, image, tb_sprite_player_frame(&player),
                            &(tb_canvas_frame_placement){.position = feet, .flip_x = facing_left});
```

**Between the two.** A game on the kit takes one decision back and keeps
the rest: `tb_canvas_sprite_from_frame()` gives the sprite the kit would
draw, to change before `tb_canvas_draw_sprite()` draws it (a squash, a
color of its own); a game that keys its images' colors loads the bitmap
itself and hands it to `tb_image_create_from_bitmap()`, and still plays
its sprites with a `tb_sprite_player`.

## A platformer's tick

What the parts are together: the tick of a small platformer, as
`tests/game/kit_2d_test.c` plays it for 420 ticks with no window and no
game loop.

```c
/* input: mapped once, read by name */
const float move = tb_input_value_of(input, 0, "move").x;
velocity.x = move * run_speed;
if (on_floor && tb_input_pressed(input, 0, "jump"))
{
    velocity.y = -jump_speed;
}
velocity.y += gravity * tick_seconds;

/* collision: one call moves the character and says what it met */
tb_move_and_slide2d_result moved = {0};
tb_move_and_slide2d(&(tb_move_and_slide2d_desc){.position = position,
                                                .size = size,
                                                .motion = tb_vec2_scale(velocity, tick_seconds),
                                                .tiles = &tiles},
                    &moved);
position = moved.position;
if (moved.on_floor && !on_floor)
{
    tb_camera2d_shake_start(&shake, tick, velocity.y / 100.0f, 0.2); /* it landed */
}
on_floor = moved.on_floor;

/* the sprite: what it is doing */
tb_sprite_player_play(&sprite, sheet, !on_floor ? "air" : move != 0.0f ? "run" : "idle");
tb_sprite_player_advance(&sprite, tick_seconds, NULL);

/* the camera */
tb_camera2d_follow(&camera, middle, &follow, tick_seconds);
tb_camera2d_clamp(&camera, level_bounds);
tb_camera2d_shake_advance(&shake, tick_seconds);
```

The game's rules are its speeds, its gravity and when it may jump. The
rest is the library's.

## Threading

Every function of `camera2d.h`, and every query of `collision2d.h`, is
thread-safe: pure, reading its arguments and writing only the value it is
given. A `tb_broadphase2d` is externally synchronized, since its queries
arrange what was put in the first time they are asked. A fade and a
transition are values of their caller's; `tb_fade_draw()` is called on the
thread that renders, inside a frame, as the canvas's functions are.

## Testing

None of it needs a window or a GPU, but the cases that make an image or
draw through the canvas, which open a window for the null backend's
renderer and are skipped where there is none.

| Tests | What they check |
| --- | --- |
| `collision2d.*` | Contacts worked by hand; simple pairs against their own formulas; for every pair of shapes, that parting them by their contact leaves them touching; rays against a march in small steps; sweeps against small steps |
| `collision2d_tiles.*` | Rectangle, ray and sweep queries against every cell tested; one-way tiles; tiles asked for by a function |
| `collision2d_broadphase.*` | Pairs and regions against every box tested against every other, for several cell sizes and bucket counts; the same pairs in the same order; no allocation once it has grown |
| `collision2d_move.*` | Landing, sliding and stopping in a corner; walking a floor of tiles and of boxes without catching on a seam; one-way platforms; a box thrown about a random level for 4,000 moves, never inside it, to the same place twice |
| `camera2d.*`, `camera2d_follow.*`, `camera2d_shake.*` | Points to the screen and back; the view against the camera; following at 30 and 240 frames a second; clamping; snapping; a shake the same for the same seed and time |
| `fade.*`, `fade_transition.*` | The eases; a fade that never jumps; the same at any frame rate; a transition that swaps once under full cover, cuts with no length, and does not count the swap's time |
| `sprite_player.*` | The step the sheet says, for every loop, in steps of any size; loops and marked frames counted however long the time; no allocation |
| `canvas_frame.*`, `image_load.*` | A trimmed, scaled, mirrored frame placed by its pivot; an image, a sheet and a grid loaded from the file system and a VFS; every failure with its reason and its file; an image widget given a path |
| `input_quick.*`, `input_recording.*` | [Input](input.md) |
| `kit_2d.*` | A platformer played for 420 ticks, and replayed from a saved recording to the same position, camera, shake and sprite frame at every tick |

## Still to come

- A canvas view that turns, for a camera that is turned (#699).
- Slopes in a grid of tiles (#700).
- `tb_game_loop_replay()` checking a recording itself (#701).
- The kit's Ruby API (#702).
- The platformer [reference application](library-benchmarks.md), an example
  built on this.
