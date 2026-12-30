# Conventions of the public API

What every module of the engine does the same way, so that a caller who has
learned one module has learned the shape of the next. [AGENTS.md](../AGENTS.md)
has the rules for writing the code; this page has the rules for the interface
that a caller sees. A new module follows them, and a change that departs from
one says why in its pull request.

## How a function reports failure

There are two kinds of failure, and they are never reported the same way.

**A caller that broke the contract** passed something the documentation
forbids: a null pointer where one is required, an index past the end, a call
from the wrong thread. That is a bug in the caller. It fails an assertion in a
build with assertions, and nothing is returned for it.

**A failure at run time** is something a correct program can meet: a file
that is not there, a disk that is full, a buffer that is too small for the
answer. The function returns it, and the caller decides what to do.

A module whose functions can fail at run time in more than one way has one
enumeration for all of them:

| Rule | Example |
| --- | --- |
| The type is `tb_<module>_result` | `tb_fs_result`, `tb_path_result` |
| Success is the value zero, named `TB_<MODULE>_OK` | `TB_FS_OK` |
| A fallible function returns the result, and gives what it produces through pointers | `tb_fs_result tb_file_open(path, flags, &file)` |
| What an output holds after a failure is documented for each function | "unchanged on error" |
| `tb_<module>_result_name(result)` names a result for a log or a message | `tb_fs_result_name(TB_FS_NOT_FOUND)` is `"not found"` |

The name is a short phrase in lower case, with static storage duration. A
value that is no result of the module is named `"unknown result"`.

**Each module has its own enumeration.** One enumeration for the whole engine
would let every function return anything, and a caller could no longer tell
from a function's type what it has to handle. What the modules share is the
names of the conditions that more than one of them meets:

| Name | Meaning | Named |
| --- | --- | --- |
| `_OK` | Success | `"ok"` |
| `_INVALID` | An argument or an input is malformed: bad UTF-8, an unknown flag, a size that is not a multiple of a page | `"invalid argument"` |
| `_NO_MEMORY` | Memory, address space, or a native resource such as a handle ran out | `"out of memory"` |
| `_TOO_LARGE` | A size or a length is over a limit, or cannot be represented | `"too large"` |
| `_BUFFER_TOO_SMALL` | The caller's buffer cannot hold the result. The function says how large it must be, and writes nothing | `"buffer too small"` |
| `_UNAVAILABLE` | An optional capability is missing on this machine or for this process. The caller falls back; this is never fatal | `"unavailable"` |
| `_OS_ERROR` | The operating system reported a failure that no other result names | `"operating system error"` |

A module names a condition of its own as it likes: `TB_FS_NOT_EMPTY`,
`TB_PATH_ESCAPE`, `TB_LOG_FILTERED`. It does not give a shared condition a
name of its own, and does not use a shared name for something else.

**Running out of memory is the exception that proves the rule.** The
allocation functions end the process when memory runs out, and have `tb_try_`
forms for callers that can recover; see [memory](memory.md). A module returns
`_NO_MEMORY` only where a caller can reasonably carry on without the memory,
as when a file is too large to read.

A function with exactly one way to fail may return `bool`, or a pointer that
is `NULL`, and need no enumeration: `tb_utf8_validate`, `tb_atom_find`.

## C that is also C++

The project is C17 and is built as C. All of it, the engine, the tools, the studio, the demos and
the tests, keeps to what C++20 takes as well, so that MSVC, GCC and Clang each build it as C++
too, and CI has them do it ([development](development.md#the-project-as-c)). What C allows and
C++ does not is written another way, most of it with `badger/language.h`:

| In C alone | In both |
| --- | --- |
| `item *made = tb_calloc(...)`, from a `void *` | `item *made = (item *)tb_calloc(...)`, or `TB_NEW(item)` |
| `(tb_vec2){x, y}` | `TB_LITERAL(tb_vec2){x, y}` |
| `&(tb_label_desc){.text = "Name"}`, as an argument | `TB_TEMPORARY(tb_label_desc, .text = "Name")` |
| `&(tb_label_desc){0}`, as an argument | `TB_TEMPORARY_ZERO(tb_label_desc)` |
| `(const float[]){0.5f, 1.0f}`, as an argument | `TB_TEMPORARY_ARRAY(float, 0.5f, 1.0f)` |
| `[TB_KEY_A] = "a"`, in a table | `TB_ENTRY(TB_KEY_A, "a")` |
| `{0}`, where the first member is an enumeration, a structure or an array, or for a `va_list` | `TB_ZERO` |
| Members named in any order; `.data.draw = x` | Members in the order they are declared; `.data = {.draw = x}` |
| A table that skips an index, or goes back | Every index in order from 0; a `switch` where most have nothing to say |
| `extern const item one;` of an object, in a header | `TB_EXTERN const item one;`, and `TB_EXTERN_C const item one = {...};` where it is defined |
| A `goto` past a declaration with a value | The declaration above the first `goto` |
| `kind++` of an enumeration | `kind = (tb_rhi_kind)(kind + 1)` |
| `_Alignas`, `_Alignof`, `_Noreturn`, `_Thread_local` | `TB_ALIGN_AS`, `TB_ALIGN_OF`, `TB_NORETURN`, `TB_THREAD_LOCAL` |
| An `enum` or `struct` defined within a structure and used outside of it | Defined before it |

C++ has no entry of a table by its index: `TB_ENTRY()` leaves the value in the place it is
written. A table with a gap would be another table, without a word from any compiler. `tools/check_tables.py` reads every table in the repository, and fails, in
CI and as the `source_checks.tables` test, on one whose indices are not each of them in order
from 0.

A type defined in a source has a name no other type of the engine has. In C it is that source's
own; in C++ its name belongs to the whole program, and only a linker that optimizes sees two
types that share one. `tools/check_type_names.py` compares the engine's sources, in CI and as the
`source_checks.type_names` test.

The examples under `examples/` are programs of somebody else's, in C, and are written as C is.

## Headers and prefixes

- **One public header for a module**, named for the module:
  `badger/table.h` declares `tb_table_*`. Including it is enough to use the
  module.
- **A name is one header's.** Two headers never define one name, so a program includes any of
  them together.
- **A public header is C++ too** ([from C++](consuming.md#from-c)). `TB_API` gives a function
  C's name in both languages, and `badger/language.h` spells what differs: `TB_LITERAL(type)`
  for a value made in place, `TB_ALIGN_OF(type)`, `TB_NORETURN`. No member is named as a C++
  keyword is, and a starting value names members in the order they are declared.
- **A source is C++ too** ([C that is also C++](#c-that-is-also-c)).
- **A platform interface has a header of its own**, because every function in
  it is implemented once for each operating system and the build checks that
  list: `platform.h`, `thread.h`, `system.h`, `virtual_memory.h`, `file.h`.
- **Where the engine builds on a platform interface, the module's header
  includes the interface's.** `badger/fs.h` is the header of the file system
  module. It includes `badger/file.h`, which holds the part that each
  operating system implements: file and directory handles, and the operations
  on names. Both use the `tb_fs_` prefix for what is about the file system as
  a whole, and code that includes `fs.h` has all of it.
- **Small math is inline.** `badger/math.h` defines its vector, quaternion
  and scalar operations as `static inline` functions, because a call into
  the shared library for each addition would cost more than the addition.
  Every other function of every module is exported from the library.
- **A function that needs nothing from the platform is not part of an
  adapter**, even when a platform interface's header declares it:
  `tb_vm_result_name` is implemented once, by the engine.

## Threading

Every public function documents one of three contracts, in these words:

- *thread-safe*: internally synchronized, or immutable;
- *stage-owned*: called only from a documented stage or thread;
- *externally synchronized*: the caller serializes access.

A function states its contract under `@par Threading` in its own comment. A
header whose functions nearly all have the same contract states it once,
under `@par Threading` in the comment that opens the file, and a function
with a different contract says so in its own. `tools/check_contracts.py`
fails, in CI and as the `source_checks.contracts` test, on a public function
that neither statement covers, or whose statement uses none of the three
terms.

The check reads the words; it cannot tell whether they are true. That is what
tests under [ThreadSanitizer](testing.md#data-races) are for. A module that
synchronizes itself has cases that use one object from several threads.
Functions that keep no state, and objects that are documented as independent
of one another, are used from eight threads at once in
`tests/core/thread_safety_test.c`, each thread with data of its own.

**Externally synchronized objects check it.** In builds with assertions, an
arena, a dynamic array, a hash table, a set, a ring buffer, a bit set, and a
list each record which thread is inside a function that changes it. A second
thread that changes or reads the object while the first is still inside fails
an assertion that names the kind of object, on every platform, Windows
included, where there is no ThreadSanitizer. The guard lives in
`src/core/exclusive.h`; its room in a public structure, such as a list, is
`tb_exclusive_check` (`badger/exclusive.h`).

- **What is checked:** functions that change the object, its destruction
  included, and functions that read its contents. A read fails when it begins
  while another thread is changing the object, and when it ends after
  another thread began a change: every change counts itself in the guard, and
  a read compares the count when it ends. Readers leave nothing in the object,
  so they run together, and a read that leaves through a trap leaves no
  trace.
- **What is not:** accessors that read one field, such as a length or a
  capacity; memory the object handed out (a pointer from `tb_array_at()`),
  once the function that returned it has left; a set's own functions, which
  its hash table checks for it; the list functions that name only a link
  (`tb_list_remove()`, `tb_list_insert_before()`, `tb_list_insert_after()`),
  which cannot reach the list; and stage-owned functions, which are for
  single-threaded startup.
- **Re-entry:** a thread may enter an object it is already inside, and may
  read an object it is changing. That also covers a test that leaves a
  function through a trap: the object stays with the test's own thread,
  which can go on using it and destroy it.
- **Cost, in a Debug build:** about 17 ns for a call that changes the object
  (a compare-exchange, an addition, and a store), and about 12 ns for a call
  that reads it (two loads on entry, one on leaving). Release, without
  assertions, has none of it.

## Comments

Every public function's comment answers the same questions in the same
places, so that a reader finds an answer where the last header had it.

| Question | Where the comment answers it |
| --- | --- |
| What is it for | Its first sentence, after `@brief` |
| What is each parameter | An `@param <name>` for every named parameter, and for nothing else; `@param[out]` for one the function writes through |
| What does it return | `@return`, on every function that returns a value and on no other |
| How does it fail | `@return` names the results a caller can meet, or says when a pointer is NULL or that it never is; `@par Errors` holds what `@return` does not, such as running out of memory |
| Whose is what it gives | Where the thing is given: `@return`, or the `@param` of a pointer the function fills; `@par Ownership` when it takes more than a phrase |
| Which thread may call it | `@par Threading`, as [Threading](#threading) says |

Tags may share a line: `@param store Required. @param slot The slot's name.`

**A comment says what its reader does not know.** A parameter's line says
whether it is required or may be NULL and what NULL means, whether it is
borrowed, copied or taken, and its unit and range. It does not repeat the
name: `@param gui The GUI` says nothing. A getter's `@return` is one phrase.

**Ownership is said in a few fixed words**, which a reader learns once:

| What is given | The words | Example |
| --- | --- | --- |
| A thing made for the caller | The function that releases it, after `for`, `with` or `by`; or "the caller's", "the caller owns" | `@return The VFS, for tb_vfs_destroy().` |
| A thing that stays another's | Whose it is, and `until`, `while` or `as long as` what; or "borrowed" | `@return The store; the saves', valid until they are closed.` |
| A thing nobody releases | "static" | `@return A string with static storage duration; never NULL.` |
| A copy | "copied", "a copy" | `@param[out] value Required; the text, copied into the caller's buffer.` |
| A handle | Whose the thing it names is, and when the handle goes "stale" | `@return The button, its parent's: stale once either is destroyed.` |

A handle is a value that names a thing its module keeps, such as `tb_widget`
or `tb_input_action`. The comment of a handle's type calls it a handle in its
first sentence, and that is how a function that returns one is known.

**`As tb_other()` hands a question on** to the comment of another function
that answers it the same way: `@return As tb_save_read().`

`tools/check_api_docs.py` checks, in the suite as `source_checks.api_docs`,
every function declared with `TB_API`: that it has a comment with a first
sentence; an `@param` for each parameter and for nothing else; an `@return`
exactly when it returns a value; the words of ownership where it returns a
pointer or a handle, and for each parameter that is a pointer to a pointer
it may write through; and, where it returns a `tb_<module>_result` or a
pointer, a failure named or the pointer's NULL spoken of. Like the check of
the threading contracts, it reads the words and cannot tell whether they are
true: a comment is written from the function's source, never to quiet the
check.

**The check is a ratchet.** `tools/api_docs_baseline.txt` holds how many
findings each header may still have, and a header that is not in it must
have none. The check fails when a header has more findings than its
baseline, and also when it has fewer, so that the change that documents a
function lowers the baseline with it:

```
python tools/check_api_docs.py --list window.h     what a header still lacks
python tools/check_api_docs.py --report            every header, the most findings first
python tools/check_api_docs.py --lower-baseline    after documenting, in the same change
```

**The first sentence is also the cheat sheet's line.**
[The C cheat sheet](c-cheatsheet.md) lists every public function on one
page, each with its signature and the first clause of its first sentence, so
that sentence says what the function is for and stands alone.
`tools/c_cheatsheet.py` writes the page from the headers, and the suite
fails, as `source_checks.c_cheatsheet`, when the page is not what it would
write: a change to a header that changes the page runs
`python tools/c_cheatsheet.py` and commits the result.

## Text files

Source and documentation are UTF-8 without a byte-order mark.
`tools/check_text.py` checks every tracked file, in CI and as the
`source_checks.text` test.
