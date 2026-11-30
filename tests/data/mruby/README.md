# mruby's own tests

The Ruby test suites of mruby 3.4.0 (tag `3.4.0`, commit
`a309524d0bc90eef077a24634db2495a6f68e318`), for the runtime the engine
carries in `src/mruby`: the core's (`core/`, from upstream `test/t`), and
those of each gem the engine builds (`gems/<gem>/`, from upstream
`mrbgems/mruby-<gem>/test`), with upstream's assertion library,
`support/assert.rb` (from `test/assert.rb`). They are copied unchanged, and
licensed under the MIT license in [LICENSE](LICENSE), as mruby is.

`tests/mruby/mruby_suite_test.c` runs every file in a state of its own, as
upstream's `mrbtest` does, and fails for any assertion that fails or any
exception that escapes. They are the evidence that the engine's changes to
mruby (docs/scripting.md) keep the language what it was. A file that tests
something the engine's runtime leaves out on purpose is named in the test,
with the reason.
