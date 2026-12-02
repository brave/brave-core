---
name: defaults/pinned-features-stopped-checked
rubric: defaults
severity: regression
---

**Rule.** Code paths that Brave's pinned features gated still check them.

**Why.** Upstream removing a feature check makes the behaviour unconditional,
whatever Brave pins.

**How to check.** The candidates remove `IsEnabled(k…)` checks of features Brave
names. Equivalent to `git diff $A $B -U0 -G'\b(kA|kB|…)\b'` over Brave's pinned
features. Keep those Brave pins, and read what the removed check guarded.

## Examples

- M162, 8221.2: `kPwaNavigationCapturing` helpers deleted with their checks,
  written `IsEnabled(::features::k…)`
  ([522285549936](https://chromium.googlesource.com/chromium/src/+/52228554993677710be32540371d992c886c9934)).
