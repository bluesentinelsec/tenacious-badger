# 0004: The script lifecycle's hooks, and how a hook decides

**Date:** 2026-11-30

**Decision:**
- An actor's hooks are `initialize`, `enter`, `ready`, `fixed_update(dt)`, `update(dt)`, `late_update(dt)`, `on_input(event)`, `on_enabled`, `on_disabled`, `on_paused`, `on_resumed` and `leave`.
- A scene's hooks are `on_enter(params)`, `on_covered(scene)`, `on_uncovered(scene)` and `on_leave`.
- The game's hooks are `boot(args)`, `on_focus(focused)`, `on_resize(width, height)`, `on_quit(request)`, `on_error(error, actor)` and `shutdown`.
- The actor's last hook is `leave`, which replaces the earlier `exit`.
- **A hook's return value is never used.** A hook that decides something calls a method on its argument: `event.consume!` stops an input reaching later actors and lower scenes, and `request.cancel!` refuses a quit.
- A hook that raises is logged with its actor and backtrace, and the game goes on. A raise in `initialize` means the instance is not made.
- The per-frame order and the full argument types are in `docs/scripting.md`.

**Why:**
- `exit` on a class replaces Ruby's `Kernel#exit` for that object.
- Ruby returns the last expression whether asked or not, so a truthy return meaning "consumed" or "cancel" would decide things by accident.

**Rules out:**
- Hooks whose return value has a meaning.
- A hook named `exit`.
