# 0006: Engine state and game state reach scripts explicitly

**Date:** 2026-11-30

**Decision:**
- **Engine state.** It reaches scenes and actors through an explicit context object that outlives every scene, like Unreal's game instance: an actor reaches it as `self.scene.game`. It carries:
  - settings (read, write, apply, revert);
  - the renderer (list backends, switch);
  - display, audio, input and rebinding, and time;
  - the scene stack, and quitting.
  
  These are what options menus need.
- **Finding actors.** Actors find one another without knowing their concrete class: by ID or path, by tag, by component, and by Ruby module used as an interface (`scene.query(Damageable)`).
- **Composition.** Actors and scenes compose: several scripts on one actor, nested actors, prefabs, the scene stack, and reusable timers, state machines and tweens.
- **Game state.** State the game defines is declared with `property` on a `Badger::State` class, so the data model checks it, writes it in full and migrates it. It reaches:
  - the whole game, as `game.state`;
  - a scene, through the flow's `params` and `result`;
  - a spawned actor, through `spawn`'s `params`.
  
  The engine defines none of its fields: a level with the player's score and power-ups is the caller's data model, not the engine's.

**Why:**
- Games need global engine state for options menus and the like.
- Actors must query others without knowing their type.
- Complex behavior must come from composition.
- Scenes and actors must receive state the caller defines.

An explicit context, rather than globals, lets tests and tools run a scene against a game of their own.

**Rules out:**
- Global singletons for engine state, such as `Badger.settings`.
- Queries by concrete class.
- Game-specific fields in the engine's data model.
