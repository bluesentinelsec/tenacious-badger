badger_demo_add(NAME level_designer TITLE "Level Designer" CATEGORY "GUI/Tools"
    DESCRIPTION "A miniature game engine editor built with the GUI: a scene with handles, a hierarchy, an inspector, assets, a console, a timeline and a profiler in a dock, with undo for every edit. Drag actors in, sculpt the terrain, and play the level."
    SOURCES level_designer.c level_editor.c editor_viewport.c editor_hierarchy.c
        editor_inspector.c editor_assets.c editor_console.c editor_timeline.c level_gallery.c
        level_world.c level_edit.c level_file.c level_console.c level_assets.c level_timeline.c
    CARD_TIME 1)
