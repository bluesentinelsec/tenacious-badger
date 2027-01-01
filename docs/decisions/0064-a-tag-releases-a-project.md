# 0064: A version's tag releases a project

**Date:** 2026-12-31

**Decision:**
- **A project is released by one command**, `badger release`, which its developer runs. It tags what
  is committed `v<version>` and pushes the tag. Nothing else releases: not a push, nor a merge.
- **The version is in one place**, `project_version` in the manifest, and is a semantic version. The
  developer raises it. A tag that is not that version's builds nothing.
- **The forge's machines build it**, from the tag, on each system. What a developer has on their
  own disk is in no release.
- **Everything that ships was tested**: both builds, on every system, or nothing is published.
- **A release has a package for people and one to debug**, for each system, whose names say the
  system and the processor, and the checksums of them all.
- **Workflows only call `badger`.** Whatever CI does, a developer can do with the same command, and
  a fix is a newer `badger` and not a change to every project's workflow.
- **One job may write to the repository**, the one that publishes.

**Why:** The author wants one command to make a repository whose CI builds, tests and packages the
program, and a release that its developer starts in an obvious way. A tag is what Go, Cargo and
GitHub release by, badger's own packages are fetched by it (decision 0036), and it says for good
which source a download was made of.

**Rules out:**
- A version raised by a robot, or taken from the tag.
- Replacing what was released: a version that has a tag is refused.
- Packages built on a developer's machine and uploaded by hand as the ordinary way.
