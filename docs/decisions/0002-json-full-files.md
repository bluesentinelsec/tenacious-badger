# 0002: Engine data is JSON, written in full

**Date:** 2026-11-29

**Decision:**
- Projects, scenes, actors and the other engine data files are JSON.
- Every key is written, defaults included.
- Writers are deterministic.
- A change to a schema migrates files by rewriting them.

**Why:** JSON matches the existing `badger-*` formats. Full files make every available key explicit to whoever reads or edits them. Deterministic writing keeps diffs in git small and local.

**Rules out:**
- Sparse files that leave defaults implicit.
- Binary or custom text formats for source data. Cooked formats are a separate matter.
