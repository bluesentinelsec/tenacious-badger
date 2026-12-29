# 0054: What a demo uses is in the repository

**Date:** 2026-12-28

**Decision:**
- **The assets a demo uses are committed**, so that a clone runs every demo on every
  platform with nothing to fetch.
- **Only what a demo uses, at the size it needs.** A pack is not committed for one file of
  it, nor a photograph finer than is seen: a sky is 2048 by 1024.
- **They are free to use and to distribute**: CC0, from a source that can be trusted, such
  as Kenney, Poly Haven and ambientCG. A README beside them names each one's source and
  license, and what was changed.
- **Vendors' libraries stay out**, as [0045](0045-ray-tracing-and-dlss.md) says.

**Why:** The Steam Deck, the Mac and any other machine get what the author's desktop has by
a clone, and what a demo shows does not depend on a site being there.

**Rules out:**
- A script that fetches a demo's assets.
- Assets whose license asks for more than the project can promise to whoever copies it.

**Replaces:** the clause of [0045](0045-ray-tracing-and-dlss.md) by which a script fetches
demo assets.
