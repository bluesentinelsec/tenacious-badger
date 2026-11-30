# 0003: Actors nest inside actors

**Date:** 2026-11-29

**Decision:**
- A scene is a tree of actors, and an actor may carry child actors: a player ship and its projectiles, for example.
- Children are keyed by stable IDs, in an explicit order.
- Scenes compose: a scene can be placed inside another as a prefab, with overrides, and scenes stack at run time.

**Why:** Games and applications are made of scenes, which contain actors, and scenes must be highly composable. Stable IDs keep merges in git local.

**Rules out:**
- A flat map of actors per scene.
- Children identified by position alone.
