# 0065: A desktop application and a game begin differently

**Date:** 2026-12-31

**Decision:**
- **`badger new --type app` makes a desktop application**: a window with menus, a button, keys of its
  own and a tested rule. It is the default.
- **`badger new --type game` makes the game** that `--type app` made before.
- **Both are of the type `app` in their manifests.** Decision 0010's four types stand. The two differ
  in the code and the values that they begin with, and in nothing that `badger` does with them.
- **They run on one loop**, `tb_app_run()`, each with its profile.
- **Each begins as a program that is tested without a window**: what it does lies in files that
  know of no window, and a desktop application's widgets are made in a GUI that nothing shows.

**Why:** The author wants someone who writes a desktop tool to be served as well as someone who
writes a game, and accepts the loop that both share where it meets the needs of a tool. A project
that begins as the wrong kind of program has to be emptied before it is begun.

**Rules out:**
- A type of project for each kind of window.
- A second loop for desktop applications.
