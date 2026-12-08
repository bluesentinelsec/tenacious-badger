# SDL_GameControllerDB

`gamecontrollerdb.txt` is vendored from
[mdqinc/SDL_GameControllerDB](https://github.com/mdqinc/SDL_GameControllerDB)
at commit `7593c5fe37f730b9a0dba7f60e1cb2d22ee6e4de`. Its upstream license is
included in `LICENSE`.

The Linux evdev backend embeds this data during the CMake build and applies
matching `platform:Linux` mappings. The engine does not link to SDL. To update
the database, replace the file and license from a reviewed upstream revision,
then update the commit above.
