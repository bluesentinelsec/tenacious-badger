# 0015: Windows coverage runs when asked, not on every change

**Date:** 2026-12-01

**Decision:** The `Coverage / Windows / MSVC` job leaves CI. It is a workflow
of its own, `Windows coverage`, started by hand on a branch:

```sh
gh workflow run windows-coverage.yml --ref <branch>
```

It does not run on pull requests, on pushes to `main` or in a release, and
no merge waits on it. Linux and macOS coverage stay in CI and hold every
source to the 80% bar on every change.

**Why:** the job took 75 minutes on average and up to 84, against 4 to 24
minutes for every other job, so every pull request waited on it. The
Visual Studio collector runs each test one at a time and cannot be made
parallel. Windows is the platform developed and tested locally the most,
and its adapters are still built and tested in CI by the Windows Debug,
Release and ASan jobs.

**Rules out:** a merge blocked on Windows coverage, and a release
that measures it. A Windows-only source can fall under the bar without CI
saying so; run the workflow, or measure locally as docs/testing.md shows,
when a change adds or reworks Windows platform code.
