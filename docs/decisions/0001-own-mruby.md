# 0001: mruby is vendored and owned as engine code

**Date:** 2026-11-29

**Decision:**
- The engine's scripting language is mruby, based on the 3.4.0 release, in `src/mruby`.
- It is engine code that we own: no longer a third-party dependency, and not a fork that tracks upstream.
- It builds with our CMake alone, and follows every rule in AGENTS.md with no exemptions: formatting, every warning as an error, the foundation idioms, the analyzers and coverage.
- One suppression is approved: GCC's `-Wanalyzer-va-arg-type-mismatch` around `mrb_vformat()`.
- mruby's MIT notice ships with the SDK and every export.

**Why:** In the author's words: "We are vendoring AND OWNING all of mruby. I want mruby to build to our project's needs and idioms." The author chose 3.4.0 over 4.0.0.

**Rules out:**
- Upgrading by re-importing upstream.
- rake, CRuby or bison at build time.
- Gems that reach files, the network, processes, time or randomness outside the engine's own APIs.
- Exemptions from any check for code under `src/mruby`.
