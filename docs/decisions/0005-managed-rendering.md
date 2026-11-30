# 0005: Scripts render through components

**Date:** 2026-11-30

**Decision:**
- Drawing and rendering are managed by the engine.
- Scripts describe what to draw through components, and the renderer draws them. The components include sprites, meshes, cameras, lights and text.
- Ergonomic helpers are permitted, such as `sprite.play("run")` and `camera.follow(player)`.

**Why:** The author's choice: rendering should be managed, with ergonomic helpers. A managed renderer can batch, cull, switch backends and recover devices without a script knowing.

**Rules out:** A script `draw` hook doing raw immediate-mode drawing.
