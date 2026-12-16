# SDL_GameControllerDB

`gamecontrollerdb.txt` is vendored from
[mdqinc/SDL_GameControllerDB](https://github.com/mdqinc/SDL_GameControllerDB)
at commit `7593c5fe37f730b9a0dba7f60e1cb2d22ee6e4de`, unmodified. Its
upstream license, the zlib license, is in `LICENSE`.

The build embeds the lines of the platform it builds for in the engine
library (`cmake/EmbedGamepadDatabase.cmake`), and the engine reads them with
code of its own (`src/platform/shared/gamepad_mapping.c`): it does not link
or load SDL. See [gamepads](../../docs/gamepad.md#mappings) and decision
[0029](../../docs/decisions/0029-sdl-gamecontrollerdb.md).

To update the database:

1. Replace `gamecontrollerdb.txt`, and `LICENSE` if it changed, from a
   reviewed upstream revision, byte for byte.
2. Record the revision above.
3. Run the tests: `platform_gamepad_mapping.every_line_of_the_database_is_read`
   reads every line of every platform, and fails on a line the engine cannot
   read.
