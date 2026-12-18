# Collections

The engine's general-purpose containers. Each has one public header under
`include/badger/`, which is its API reference.

| Collection | Header | Use it for |
| --- | --- | --- |
| [Dynamic array](#dynamic-array) | `array.h` | Elements of one type, in order, stored contiguously. The default choice. |
| [Bit vector](#bit-vector) | `bit.h` | One bit for each of a fixed number of things, with set operations. |
| [Ring](#ring) | `ring.h` | A queue: elements added and removed at both ends in constant time. |
| [History](#history) | `history.h` | The undo of a tool: actions taken back and made again, grouped and merged. |
| [List](#list) | `list.h` | Membership: objects that join and leave sets in constant time, without allocation. |
| [Table](#table) | `table.h` | Lookup: a value found by its key in constant time, with keys of any kind. |
| [Set](#set) | `set.h` | Membership by value: whether something is in, with union, intersection, and difference. |
| [Sorting](#sorting) | `sort.h` | Putting an array in order, and finding a place in a sorted one. |

## What they have in common

- **The caller chooses the allocator.** A collection that owns memory takes a
  `const tb_allocator *` when it is created and gets all of its memory there.
  NULL is the engine's heap. See
  [Choosing the allocator of one object](memory.md#choosing-the-allocator-of-one-object).
- **Create and destroy.** `tb_<collection>_create` returns an object the caller
  owns, and `tb_<collection>_destroy` releases it. Destroying NULL does nothing.
  A collection in an arena need not be destroyed: the arena releases it.
- **Elements are plain bytes.** A collection copies elements with `memcpy` and
  never runs code for them. An element that owns something else, such as a
  block from `tb_malloc`, must have that released before the element is
  removed or the collection destroyed.
- **Running out of memory is fatal**, as everywhere in the engine. Where a
  caller can sensibly recover, a collection offers one fallible function,
  such as `tb_array_try_reserve`, to get the memory first.
- **Misuse is a contract violation.** An index out of range, a NULL collection,
  or a pop from an empty collection fails a `TB_ASSERT` in builds with
  assertions and is undefined in builds without. These are programming errors,
  not conditions to handle.
- **No locks.** A collection is externally synchronized: the caller serializes
  every call that names the same object.

The [list](#list) differs in one way: it is intrusive. It owns no memory, takes
no allocator, and is initialized in place instead of created.

The [table](#table) and the [set](#set) hold pointers instead of elements by
value: they store the keys, values, and members they are given and do not own
what those point to.

## Dynamic array

`tb_array` holds elements of one type by value, one after another, and grows as
elements are added. Iterating it is as fast as memory allows, and an element
costs exactly its own size.

```c
tb_array *const scores = TB_ARRAY_CREATE(NULL, int);

TB_ARRAY_PUSH(scores, int, 40);
TB_ARRAY_PUSH(scores, int, 2);
for (size_t index = 0; index < tb_array_length(scores); index++)
{
    total += *TB_ARRAY_AT(scores, int, index);
}
tb_array_destroy(scores);
```

| Need | Use |
| --- | --- |
| Create | `TB_ARRAY_CREATE(allocator, type)`, or `tb_array_create(allocator, size, alignment)` |
| Add at the end | `TB_ARRAY_PUSH(array, type, value)`, `tb_array_push(array, &element)`, `tb_array_append(array, elements, count)` |
| Read or write in place | `TB_ARRAY_AT(array, type, index)`, `TB_ARRAY_DATA(array, type)` |
| Copy an element out or in | `tb_array_get(array, index, &element)`, `tb_array_put(array, index, &element)` |
| Add in the middle | `tb_array_insert(array, index, &element)` |
| Remove, keeping order | `tb_array_remove(array, index, &element)` |
| Remove, in constant time | `tb_array_remove_unordered(array, index, &element)` |
| Remove from the end | `tb_array_pop(array, &element)` |
| Change the length | `tb_array_resize(array, length)`, `tb_array_clear(array)` |
| Control the storage | `tb_array_reserve`, `tb_array_try_reserve`, `tb_array_shrink_to_fit` |
| Duplicate | `tb_array_copy(array, allocator)` |

**Prefer the typed macros.** The functions work on `void *` and an element
size. The `TB_ARRAY_*` macros name the element type, return typed pointers, and
in builds with assertions check that the type has the size the array was
created with, which catches an array used as the wrong type.

**Keep an index, not a pointer.** A pointer to an element, or to the storage, is
valid until the array next grows, shrinks its storage, or is destroyed, and any
function that adds an element may grow it. To keep pointers valid across a run
of additions, reserve the final size first.

**Growth.** The capacity doubles when it runs out, starting at eight elements,
so appending one element at a time copies each element a constant number of
times on average. The capacity never shrinks unless `tb_array_shrink_to_fit` is
called. An array in an arena that is the arena's most recent block grows in
place and copies nothing.

**Removing.** `tb_array_remove` moves every later element down, which costs time
in proportion to their number. When the order of elements does not matter,
`tb_array_remove_unordered` moves the last element into the gap instead.

## Bit vector

`tb_bit` holds a fixed number of bits, one for each of N things: which
components an entity has, which objects are visible, which slots of a pool are
taken. It packs 64 bits to a word, and whole vectors combine a word at a time.

```c
tb_bit *const taken = tb_bit_create(NULL, slot_count);
const size_t slot = tb_bit_find_clear(taken, 0);

if (slot != TB_BIT_NOT_FOUND)
{
    (void)tb_bit_put(taken, slot, true);
}
```

| Need | Use |
| --- | --- |
| Create, copy, destroy | `tb_bit_create(allocator, length)`, `tb_bit_copy(bits, allocator)`, `tb_bit_destroy(bits)` |
| Read or write one bit | `tb_bit_get(bits, index)`, `tb_bit_put(bits, index, value)` |
| Change a range | `tb_bit_set`, `tb_bit_clear`, `tb_bit_flip`, each with `(bits, begin, end)` |
| Count the set bits | `tb_bit_count(bits)` |
| Find the next set or clear bit | `tb_bit_find_set(bits, from)`, `tb_bit_find_clear(bits, from)` |
| Step through the set bits | `tb_bit_next_set(bits, &cursor, &index)` |
| Visit every bit | `tb_bit_visit(bits, visitor, context)` |
| Compare two vectors | `tb_bit_equal`, `tb_bit_is_subset`, `tb_bit_is_proper_subset` |
| Combine two vectors | `tb_bit_union`, `tb_bit_intersection`, `tb_bit_difference`, `tb_bit_symmetric_difference` |

**Ranges are half-open.** A range is given as `begin` and `end` and holds the
bits from `begin` up to, but not including, `end`, so `tb_bit_set(bits, 0,
tb_bit_length(bits))` sets every bit and a range with `begin == end` is empty.

**The length is fixed.** A vector is created with its length and allocates once.
The functions that take two vectors require them to have the same length.

**Combining changes the first vector in place** and allocates nothing, which is
what a mask test in a hot loop needs. To keep the original, combine into a copy:

```c
tb_bit *const either = tb_bit_copy(mine, allocator);

tb_bit_union(either, theirs);
```

**To walk the set bits**, step through them with a cursor. It passes over
whole words of clear bits and keeps its place from one bit to the next:

```c
tb_bit_cursor cursor = {0};
size_t index = 0;

while (tb_bit_next_set(visible, &cursor, &index))
{
    draw(objects[index]);
}
```

The vector must not change during the walk. A loop that changes bits as it
goes searches from one past each result instead, with
`tb_bit_find_set(visible, index + 1)`, which is slower and sees every change.

## Ring

`tb_ring` is a sequence that grows and shrinks at both ends: the collection for
queues. Events waiting to be handled, commands waiting to run, and the last N
samples of a measurement all go in at one end and come out at the other. Both
ends take constant time, because the elements live in a circular buffer whose
start travels around it; nothing between the ends is ever moved.

```c
tb_ring *const pending = TB_RING_CREATE(NULL, event);

TB_RING_PUSH_BACK(pending, event, incoming);
while (tb_ring_length(pending) > 0)
{
    event next = {0};

    tb_ring_pop_front(pending, &next);
    handle(&next);
}
```

| Need | Use |
| --- | --- |
| Create, destroy | `TB_RING_CREATE(allocator, type)`, `tb_ring_destroy(ring)` |
| Add at an end | `TB_RING_PUSH_BACK(ring, type, value)`, `TB_RING_PUSH_FRONT(ring, type, value)` |
| Remove from an end | `tb_ring_pop_front(ring, &element)`, `tb_ring_pop_back(ring, &element)` |
| Read or write by index | `TB_RING_AT(ring, type, index)`, `tb_ring_get`, `tb_ring_put` |
| Add or remove in the middle | `tb_ring_insert(ring, index, &element)`, `tb_ring_remove(ring, index, &element)` |
| Rotate | `tb_ring_rotate_left(ring, count)`, `tb_ring_rotate_right(ring, count)` |
| Control the storage | `tb_ring_reserve`, `tb_ring_try_reserve`, `tb_ring_shrink_to_fit`, `tb_ring_clear` |

**Index 0 is the front.** Elements are numbered from the front, wherever they
are in the buffer. `tb_ring_push_front` makes the new element index 0 and raises
every other index by one.

**The elements are not one block.** The sequence may wrap from the end of the
buffer to its start, so a ring has no pointer to all of its elements. Use a
dynamic array when the elements must be contiguous, and a ring when they come
and go at both ends.

**A queue that stays short never allocates again.** Once the buffer is large
enough for the longest the queue gets, elements go round it indefinitely.
Reserve that length up front to do all the allocation at startup.

**Inserting and removing in the middle** move the elements on the shorter side
of the index, so the cost depends on the distance from the nearer end.

**Rotating left** moves the front element to the back, `count` times: the
element that was at index `count` becomes index 0. A full ring rotates by moving
its start, without touching an element. A ring of clients rotated left by one
gives the next client its turn.

**A ring is not a queue between threads.** It has no lock. A bounded queue for
handing work from one thread to another is a different structure.

## List

`tb_list` is an intrusive doubly linked list: the links live inside the
elements. An element joins a list by embedding a `tb_list_link` in its own
structure, so the list allocates nothing and takes no allocator. Adding and
removing an element rewrites a few pointers, and removal needs only the element
itself, not a search for it.

```c
typedef struct projectile
{
    vector position;
    tb_list_link link; /* membership of the active or the free list */
} projectile;

tb_list active = TB_LIST_INIT(active);

tb_list_push_back(&active, &shot->link);
for (tb_list_link *link = tb_list_first(&active); link != NULL;
     link = tb_list_next(&active, link))
{
    projectile *const each = TB_LIST_ENTRY(link, projectile, link);
    ...
}
tb_list_remove(&shot->link); /* constant time, from wherever it is */
```

| Need | Use |
| --- | --- |
| Make a list empty | `TB_LIST_INIT(list)`, `tb_list_init(&list)` |
| Add at an end | `tb_list_push_front(&list, &link)`, `tb_list_push_back(&list, &link)` |
| Add next to an element | `tb_list_insert_before(&position, &link)`, `tb_list_insert_after(&position, &link)` |
| Remove an element | `tb_list_remove(&link)` |
| Remove from an end | `tb_list_pop_front(&list)`, `tb_list_pop_back(&list)` |
| Walk | `tb_list_first`, `tb_list_last`, `tb_list_next`, `tb_list_previous` |
| Get the element of a link | `TB_LIST_ENTRY(link, type, member)` |
| Measure | `tb_list_is_empty(&list)`, `tb_list_length(&list)`, `tb_list_link_is_linked(&link)` |
| Whole lists | `tb_list_append(&list, &other)`, `tb_list_reverse(&list)`, `tb_list_to_array(&list, links, capacity)` |

**Use it for membership, not storage.** A list suits objects that move between
sets: projectiles between "active" and "free", entities waiting on an event.
Walking a list follows pointers through memory, which is slow for anything
visited every frame. Values that are stored and scanned belong in a dynamic
array.

**One link, one list.** A link is in at most one list at a time. An element that
must be in several lists at once embeds one link for each, and `TB_LIST_ENTRY`
names which.

**Initialize before use.** A list is made empty with `TB_LIST_INIT` or
`tb_list_init`; a zero-initialized `tb_list` is not a valid list. A link starts
zero-initialized, which means "in no list", and `tb_list_remove` returns it to
that state. Builds with assertions use this to catch a link added to a list
twice, removed twice, or used with a list that was never initialized.

**The list borrows its elements.** Remove an element before releasing or
reusing its memory. Do not move or copy a `tb_list` while it has elements: they
point back at it.

**Removing while walking.** Take the next link before removing the current one:

```c
tb_list_link *link = tb_list_first(&active);

while (link != NULL)
{
    tb_list_link *const next = tb_list_next(&active, link);

    if (has_expired(TB_LIST_ENTRY(link, projectile, link)))
    {
        tb_list_remove(link);
    }
    link = next;
}
```

**The length is counted.** `tb_list_length` walks the list. A caller that needs
the length often keeps its own count.

## Table

`tb_table` is a hash table: it finds a value by its key in constant time on
average, however many entries it holds. Console variables by name, assets by
path, components by entity: anything that is looked up rather than scanned.

```c
tb_table *const variables = tb_table_create(NULL, 0, NULL, NULL);

(void)tb_table_put(variables, tb_atom_string(names, "r_fov"), &fov);
variable = tb_table_get(variables, tb_atom_string(names, typed_name));
tb_table_destroy(variables);
```

| Need | Use |
| --- | --- |
| Create, copy, destroy | `tb_table_create(allocator, capacity_hint, hash, equal)`, `tb_table_copy`, `tb_table_destroy` |
| Store a value | `tb_table_put(table, key, value)`, which returns the value it replaced |
| Look a key up | `tb_table_get(table, key)`, `tb_table_contains(table, key)`, `tb_table_find(table, key, &entry)` |
| Remove | `tb_table_remove(table, key, &entry)`, `tb_table_clear(table)` |
| Go through every entry | `tb_table_next(table, &cursor, &entry)`, `tb_table_visit(table, visitor, context)`, `tb_table_to_array` |
| Control the storage | `tb_table_reserve`, `tb_table_try_reserve`, `tb_table_shrink_to_fit`, `tb_table_capacity` |

**Keys and values are pointers that the table borrows.** It stores them and
never copies, compares, or releases what they point to, except through the
functions it was given. Whatever a key or value points to must outlive its
entry.

**Three kinds of key cover most uses:**

| Key | Create with | Two keys are equal when |
| --- | --- | --- |
| An [atom](strings.md#atoms), or any object | `NULL, NULL` | they are the same pointer |
| An integer, cast to a pointer | `NULL, NULL` | they are the same number |
| A C string | `tb_table_string_hash, tb_table_string_equal` | they have the same bytes |

For anything else, pass a hash function and an equality function of your own;
[`hash.h`](strings.md#hashing) has the pieces to build the hash from. Keys that
are equal must have the same hash.

**Atoms are the best keys for names.** Interning the name once turns every
later lookup into hashing one address and comparing pointers, with no string
read at all.

**A missing key and a NULL value look the same to `tb_table_get`.** A table
that stores NULL values tells them apart with `tb_table_contains` or
`tb_table_find`.

**Putting over a key keeps the first key.** With string keys, the pointer the
table holds is the one from the first put; a later put of an equal string
replaces the value only.

**Going through the entries** is in no particular order, and the order changes
when the table grows. With keys compared by address it follows the addresses,
which can differ from one run of the program to the next: code that must do
the same thing in every run, such as a simulation that is replayed, sorts the
entries or keeps the order it needs in an array. The simplest way to go
through them needs no callback:

```c
size_t cursor = 0;
tb_table_entry entry = {0};

while (tb_table_next(table, &cursor, &entry))
{
    release(entry.value);
}
```

Do not add or remove entries while going through them. `tb_table_visit` checks
that rule with an assertion, and lets the visitor replace the value of the
entry it is given.

**How it is built.** The entries are in one array, and an entry sits at or just
after the place its hash names, next to the entries it collides with: a lookup
usually touches one cache line. Removing an entry moves its neighbors back into
the gap, so a table that entries come and go from at a steady size never
degrades and never needs rebuilding. The array doubles when it would become
more than three quarters full, and each entry costs three words.

## Set

`tb_set` holds members and no values: it answers whether something is in it.
It takes the same kinds of member as a table takes keys, and is a table
underneath.

```c
tb_set *const visible = tb_set_create(NULL, 0, NULL, NULL);

(void)tb_set_put(visible, entity);
if (tb_set_contains(visible, other_entity))
{
    ...
}
tb_set_destroy(visible);
```

| Need | Use |
| --- | --- |
| Create, copy, destroy | `tb_set_create(allocator, capacity_hint, hash, equal)`, `tb_set_copy`, `tb_set_destroy` |
| Add, remove | `tb_set_put(set, member)`, which reports whether it was new; `tb_set_remove`, `tb_set_clear` |
| Test membership | `tb_set_contains(set, member)`, `tb_set_find(set, member, &stored)` |
| Go through every member | `tb_set_next(set, &cursor, &member)`, `tb_set_visit`, `tb_set_to_array` |
| Compare two sets | `tb_set_equal`, `tb_set_is_subset`, `tb_set_is_proper_subset` |
| Combine two sets | `tb_set_union`, `tb_set_intersection`, `tb_set_difference`, `tb_set_symmetric_difference` |
| Control the storage | `tb_set_reserve`, `tb_set_try_reserve`, `tb_set_shrink_to_fit`, `tb_set_capacity` |

**Combining makes a new set.** `tb_set_union(left, right, allocator)` and the
others leave their operands alone and return a set the caller owns, in the
allocator named. Give them an arena to combine freely and release every
intermediate result at once.

**Both operands need the same hash and equality functions**, since a result
could not otherwise say which members are equal. Mixing them is a contract
violation, and so is a NULL operand: an empty set is a set that was created
and has no members.

**Members that are small numbers from a fixed range** belong in a
[bit vector](#bit-vector), which is far smaller and combines whole words at a
time.

## History

`badger/history.h` is the undo of a tool: a history of **actions**, each a
few bytes that say what changed and two functions, one that takes the
change back and one that makes it again. It holds no opinion of what is
edited.

```c
tb_history *history = tb_history_create(NULL);
actor->at = to; /* the edit itself is the caller's */
tb_history_push(history, &(tb_history_action){
    .name = "Move", .data = &(moved){actor, from, to}, .size = sizeof(moved),
    .undo = move_back, .redo = move_again});
tb_history_undo(history); /* actor->at is `from` again */
```

| Function | What |
| --- | --- |
| `tb_history_push` | record an action whose edit is done; what could be made again is released |
| `tb_history_undo`, `tb_history_redo` | take the last step back, or make it again |
| `tb_history_begin`, `tb_history_end` | a group: the actions between them are one step |
| `tb_history_seal` | end a gesture: the next action is a step of its own |
| `tb_history_mark_saved`, `tb_history_saved` | whether what is edited is as it was last saved |
| `tb_history_undo_name`, `tb_history_redo_name` | what a menu calls the next step: "Undo Move" |
| `tb_history_clear` | release every action, as when what they point to is gone |

Actions pushed one after another with the same `merge` key are one step
that goes from where the first started to where the last ended, as a
slider dragged pushes an action a frame. A history keeps its newest 256
steps unless told otherwise. An action pushed from inside another's `undo`
or `redo` records nothing, so code that edits through the functions that
record edits can be called to take an edit back. The GUI's
[inspector](gui.md#the-inspector) pushes its edits into one.

## Sorting

`sort.h` sorts arrays of any element type in place, and finds where a key
belongs in a sorted array. It replaces the C library's `qsort` and `bsearch`,
which `tools/check_foundation.py` rejects elsewhere.

```c
static int by_depth(const void *left, const void *right, void *context)
{
    const draw *const first = left;
    const draw *const second = right;

    (void)context;
    return (first->depth > second->depth) - (first->depth < second->depth);
}

tb_sort(draws, draw_count, sizeof(draws[0]), by_depth, NULL);
```

| Need | Use |
| --- | --- |
| Sort, with no memory and no promise about equal elements | `tb_sort(elements, count, size, compare, context)` |
| Sort, keeping equal elements in the order they had | `tb_sort_stable(elements, count, size, compare, context, allocator)` |
| Find a key, or where to insert it | `tb_sort_lower_bound(elements, count, size, &key, compare, context)` |

**The comparison takes a context**, the last argument of each function, so it
can reach whatever else it needs (a table of names, a camera position, a sort
direction) without a global. It returns negative, zero, or positive, as for
`qsort`, and must be a consistent order. One that is not, such as a
floating-point comparison that meets a NaN, gives an unspecified order but
never loses, duplicates, or reaches past an element.

**The order is the same on every platform.** `qsort` is not stable, and the C
libraries of Windows, Linux, and macOS order equal elements differently. These
algorithms are the engine's own, so for the same input and comparison every
platform and every build gives the same result, equal elements included. A
test checks a fixed sort against one digest on every platform in CI. This is
what deterministic simulation and replays rely on.

**Which to use.**

- **`tb_sort`** is introsort: quicksort with a median pivot, finished by
  heapsort if the pivots turn out poor and by insertion sort for short ranges.
  It is O(n log n) in the worst case, even on input built to defeat its pivot
  choice, and allocates nothing. Equal elements end in an unspecified but
  fixed order.
- **`tb_sort_stable`** is merge sort, and keeps equal elements in the order
  they had. It takes a scratch buffer of half the array from the allocator
  given (NULL for the heap; a frame's arena suits it), and releases it before
  returning. An array that is already sorted costs one comparison per
  element, and an array of up to 16 elements needs no memory.
- **`tb_sort_lower_bound`** is binary search. It returns the index of the
  first element that does not go before the key, or the count when every
  element does: the key is present when the element there compares equal.
  The comparison gets an element as its left argument and the key as its
  right, so the key may be of another type, such as a name to find among
  records.

`tb_bench sort` measures both sorts beside `qsort`.
