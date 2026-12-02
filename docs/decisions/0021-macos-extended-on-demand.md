# 0021: Most macOS jobs run when asked, not on every change

**Date:** 2026-12-02

**Decision:** One macOS job stays in CI on every pull request and every push
to `main`: `macOS / AppleClang / Release`, which runs the full suite, the
installed SDK, the consumers and the desktop export. The other five leave CI
for a workflow of their own, `macOS extended`, started by hand on a branch:

```sh
gh workflow run macos-extended.yml --ref <branch>
```

It holds `macOS / AppleClang / Debug`, `Static analysis / macOS / AppleClang`,
`Coverage / macOS / AppleClang`, `macos-26 / AppleClang ASan + UBSan` and
`macos-26 / AppleClang TSan`. A release still runs all five, and publishes
only when they pass. In the author's words: "Move the cancel-prone macOS job
to adhoc / on demand only. We already get a lot of macOS coverage locally via
SSH."

**Why:** every pull request queued about seven jobs on `macos-26`, and
GitHub's limits on its macOS runners cancelled them unrun after one to two
hours, costing hours of reruns for each pull request (#489). macOS is built
and tested locally over SSH, and the Release job keeps every change building
and passing the full suite on macOS in CI.

**Rules out:** a merge blocked on macOS Debug, macOS static analysis, macOS
coverage or the macOS sanitizers, and a release that skips them. A change can
break one of them without CI saying so; run the workflow before a release,
and after a change to macOS platform code or to code those jobs alone would
catch, such as a data race or a source under the coverage bar that only
macOS compiles.
