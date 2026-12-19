/* The kit: a native module that adds one entry to each registry a program
 * lends it. This header is what a program that uses the module needs to
 * know of it: the names of what it adds, and the one type of its own that a
 * program reads. The module is kit.c. */
#ifndef KIT_H
#define KIT_H

#include <stdint.h>

/* The module's name in a registry of modules, and its version. */
#define KIT_MODULE_NAME "badger.example/kit"
#define KIT_MODULE_VERSION "1.0.0"

/* An application profile: a console GUI of a board of meters. */
#define KIT_PROFILE "kit_board"

/* A component type, with one field, `speed`, in turns a second, and the
 * behavior that serves it: the component's actor turns while its scene
 * runs. */
#define KIT_COMPONENT "kit_spinner"

/* What tb_actor_behavior_state() gives for a `kit_spinner`: how far the
 * actor has turned. It lives while the component's scene runs. */
typedef struct kit_spinner_state
{
    double speed;     /* turns a second, as the component says */
    double turns;     /* turns made since the scene started */
    uint64_t updates; /* updates that turned it */
} kit_spinner_state;

/* A file format, and the type of its root. A file of version 1 called its
 * `title` a `name`; the format's migration renames it. */
#define KIT_FORMAT "kit-notes"
#define KIT_FORMAT_VERSION 2
#define KIT_NOTES_TYPE "kit_notes"

/* A command: `PROGRAM kit-greet [WHO]`. */
#define KIT_COMMAND "kit-greet"

/* A kind of widget, with one property, `value`, from 0 to 1: a bar filled
 * that far. */
#define KIT_WIDGET "kit_meter"

/* A look. */
#define KIT_LOOK "kit_slate"

/* A native library of Ruby, which a script requires by the module's name:
 * `require("badger.example/kit")`. It defines `Kit::Dial`, a dial in C:
 * `Kit::Dial.new(speed)` in turns a second, `dial.turn(seconds)`, which
 * returns the turns made so far, and `dial.turns`; and `Kit::Error`, which
 * `new` raises for a speed below zero. */
#define KIT_RUBY_LIBRARY KIT_MODULE_NAME
#define KIT_RUBY_CLASS "Kit::Dial"
#define KIT_RUBY_ERROR "Kit::Error"

#endif
