# 0063: A program's files are live, inside it or beside it, and it is written the same

**Date:** 2026-12-31

**Decision:**
- **A project names the directories it ships**, `build.directories` in its manifest, and `data`
  is the one it has unless it says so.
- **While it is developed they are directories.** A debug build reads them where they are, so that
  what changes there needs no build.
- **When it ships they are one compressed package**, inside the program or in a `.bpk` file beside
  it, as Doom has its `.wad`. The manifest says which, and a flag says otherwise for one build. A
  debug package has them too.
- **The package can be obfuscated by a password.** The password is not in the program, and the key
  it gives is there in parts, so that `strings` shows neither. This deters casual extraction. It is
  not security, and every place that offers it says so.
- **One call mounts them all three ways**, `tb_vfs_mount_carried()`, and the application runner
  makes it. A program's code does not know which it is.
- **C, C++ and Ruby share the options and the password's key.**

**Why:** The author wants a program to ship as one file, or beside its files, with neither open to
who looks with a tool of a minute, and to work on plain directories until then. A program that had to
be written differently for each would be tested in one form and shipped in another.

**Rules out:**
- A library with its files beside it: it is loaded from wherever its user puts it.
- A build that fails for the want of a password: a key is made, and kept, where none is given.
- Offering obfuscation as protection.

**Adds to:** decision 0022, which has the same for tools in Ruby, and 0044, by which assets are
read from disk while a program is developed.
