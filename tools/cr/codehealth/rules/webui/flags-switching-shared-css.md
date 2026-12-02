---
name: webui/flags-switching-shared-css
rubric: webui
severity: regression
---

**Rule.** Brave's overrides of shared WebUI CSS still win when a flag sets a
host attribute that enables `:host-context([…])` blocks.

**Why.** Those blocks' selectors outrank Brave's plain overrides, so the flag's
flip quietly replaces Brave's styles.

**How to check.** The candidates flip a WebUI feature, change a
`:host-context([…])` block in a file Brave overrides, or stop setting a flag's
attribute on a page's `<html>`. Intersect the classes in such blocks with
Brave's `chromium_src/ui/webui/resources/**/*.css`, and for a page that drops
the attribute, grep Brave's `chromium_src/**/*.css` for blocks keyed on it,
which stop applying there.

## Examples

- M158, 8127.2: `kWebUIRoundedIcons` replaced Brave's edit and folder icons.
- M162, 8230.1: Settings and Bookmarks stopped setting `[webui-refresh-2026]`,
  so Brave's `cr-slider`, `cr-dialog` and folder tree blocks keyed on it lapsed.
