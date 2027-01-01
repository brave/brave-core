# Modularization and Circular Dependencies

Rules for splitting Brave code into small GN targets and for removing
`allow_circular_includes_from`. They follow upstream's Project Bedrock
([`//docs/chrome_browser_design_principles.md`](https://chromium.googlesource.com/chromium/src/+/main/docs/chrome_browser_design_principles.md))
and the "Remove allow_circular_includes_from" LSC
([crbug.com/556482973](https://crbug.com/556482973)). For the task list see
[brave-browser#59199](https://github.com/brave/brave-browser/issues/59199).

<a id="MOD-001"></a>

## ❌ Never Add `allow_circular_includes_from`

**Never add an `allow_circular_includes_from` entry, and never set the key on a
new target.** There are no exceptions. This covers:

- a new entry in an existing list, such as
  `brave_chrome_browser_allow_circular_includes_from` or
  `brave_ui_allow_circular_includes_from`;
- the key on a new target, including an `:impl` that lists
  `//chrome/browser:browser_public_dependencies`, a pattern found in some
  upstream code.

Only the second case fails the build:
[`//.gn`](https://chromium.googlesource.com/chromium/src/+/main/.gn) accepts the
key only on the targets in `//brave/build/circular_includes_brave.gni`. A new
entry in an existing list builds cleanly, so reviewers must catch it.

When a file needs a header that it can only reach through a cycle, leave the
file where it is (MOD-005), or remove the cycle with MOD-003 or MOD-006.

---

<a id="MOD-002"></a>

## ✅ Every Directory Gets Its Own `BUILD.gn`

**New code goes in a feature directory with a standalone `BUILD.gn`, never in
`brave_chrome_browser_sources` (`sources.gni`, compiled into
`//brave/browser:core`), `//brave/browser/ui:ui` or the `//brave/test:*` source
lists.** Place it in `//brave/components/<feature>` when it has no `//chrome`
dependency, otherwise in `//brave/browser/<feature>` (or
`//brave/browser/ui/<feature>`).

Adding deps and other non-source configuration to upstream targets through
`sources.gni` is fine.

See also [BS-057](./build-system.md#BS-057) and
[`gni_sources.md`](../gni_sources.md).

---

<a id="MOD-003"></a>

## ✅ Split Headers From Implementation

**A target that other modules include from is a headers target; the `.cc` files
go in `:impl`.** Consumers depend on the headers target. Only the linking
targets (`//brave/browser:core` through `brave_chrome_browser_deps`, or
`//chrome/browser:browser`) depend on `:impl`.

```gn
source_set("foo") {
  sources = [ "foo.h", "foo_factory.h" ]
  # Only deps whose types appear in these headers.
  public_deps = [ "//components/keyed_service/core" ]
}

source_set("impl") {
  sources = [ "foo.cc", "foo_factory.cc" ]
  deps = [
    ":foo",
    "//chrome/browser/profiles:profile",
  ]
}
```

Use a single target with `public = [...]` and `sources = [...]` when the module
is small and has few consumers.

- `public_deps` is transitive. List a dep there only if its types appear in the
  target's public headers.
- Name the headers target after the directory (`:foo`); use `:impl` for the
  implementation. Tests go in `:unit_tests` and `:browser_tests`.
- `:browser_tests` sets `defines = [ "HAS_OUT_OF_PROC_TEST_RUNNER" ]`.
- Keep `if (is_android)`, `if (toolkit_views)` and buildflag guards identical to
  the ones around the files before the move; guard each dep like its source.

---

<a id="MOD-004"></a>

## ✅ Break Cycles at the Include, Not in GN

**`allow_circular_includes_from = [ B ]` on target `A` requires `A` to depend on
`B`, and lets `B` include `A`'s headers against the dependency direction. To
remove the entry, delete it, then apply the first row that matches.**

Target `A` _includes_ target `B` when `A`'s sources `#include` `B`'s public
headers (or `sources` with `friend`); `A` should depend on `B` exactly then.

| Situation                                                                                                                                              | Fix                                                                                                                                          |
| ------------------------------------------------------------------------------------------------------------------------------------------------------ | -------------------------------------------------------------------------------------------------------------------------------------------- |
| `A` does not transitively depend on `B`, or `B` does not include `A`                                                                                   | The entry is dead. Run `gn check --fix`.                                                                                                     |
| `B` includes a header that is in `A` only because `A` is a monolith (`brave_chrome_browser_sources`, `//brave/browser/ui:ui`, `//chrome/browser:core`) | Brave header: move it into its own headers target (MOD-003). Upstream header: keep the entry and record it as blocked in the tracking issue. |
| `A` includes `B` and `B` includes `A`                                                                                                                  | Real cycle. Extract the shared declarations into a third headers target, or merge the two targets.                                           |
| `A` is a `component`/`static_library` with `public`/`sources`                                                                                          | Move the sources into `A_sources`, make `A` a `group` (see the `/modularize-brave-browser` skill).                                           |
| `B` includes `A`, and `A` depends on `B` without including it                                                                                          | Backwards arrow. Make `B` depend on `A`, then fix the loop `gn gen` reports by deleting the edge with no matching `#include`.                |

Verify with `gn check` on every platform the files build on, and for pure
metadata changes confirm the Ninja graph is unchanged with
`siso query graph -C <out> > baseline.jsonl` before and `modified.jsonl` after.

---

<a id="MOD-005"></a>

## ❌ No Hacks to Silence `gn check`

- Never use `check_includes = false`.
- Never use `// nogncheck`, except `// nogncheck crbug.com/40147906` for
  conditional includes GN cannot model.
- Never use `-=` on `sources`, and never list one file in two targets.
- Never depend on `//chrome/browser:browser_public_dependencies`, which upstream
  has removed; list the direct deps instead.
- Keep headers targets the same on every platform, unless a platform-only header
  forces a split.
- A module that includes a header still owned by a monolith (`//chrome/browser`,
  `//chrome/test:unit_tests`) stays in the monolith until that header's owner is
  modularized.

---

<a id="MOD-006"></a>

## ✅ Break the Design Cycle With Injection or Inversion

Most cycles come from one of these. Prefer fixing the cause over relocating
files.

- **`Browser*` / `BrowserView*`**: pass what is needed (`PrefService*`,
  `TabInterface&`, `BrowserWindowInterface*`) in the constructor. Do not look up
  a window with global lookups such as
  `BrowserCollection::FindBrowserWithTab()`; use
  `tab->GetBrowserWindowInterface()`.
- **Feature state**: expose through `UnownedUserData` (`X::From(tab)`) so
  consumers depend on the headers target of `X`, not on the owner
  (`BraveTabFeatures`, `BrowserWindowFeatures`).
- **Subclassing an upstream class from `//brave`**: make the Brave class a
  template over its base, so the Brave target does not depend on the upstream
  target. Only the upstream target depends on the Brave one, through the
  `chromium_src` override that swaps the class in (example below).
- **Push vs pull**: a coordinator that both queries and is called back by its
  children forms a cycle. Pick one direction.
- **Factory split**: `BrowserContextKeyedServiceFactory` getters (`.h`) may live
  in the headers target while the `.cc` that wires dependencies lives in
  `:impl`.

```cpp
// brave/browser/foo/brave_foo.h
template <typename ChromeFoo>
class BraveFoo : public ChromeFoo {
  ...
};

// chromium_src/chrome/browser/foo/foo_owner.cc
#include "brave/browser/foo/brave_foo.h"
// Included before the define so the declaration of ChromeFoo is not renamed.
#include "chrome/browser/foo/chrome_foo.h"
#define ChromeFoo BraveFoo<ChromeFoo>
#include <chrome/browser/foo/foo_owner.cc>
#undef ChromeFoo
```

See also the Chromium cookbook:
[Recipes for Breaking Chrome Dependencies](https://www.chromium.org/developers/design-documents/cookbook/#recipes-for-breaking-chrome-dependencies)
and
[Dependency Inversion](https://www.chromium.org/developers/design-documents/cookbook/#dependency-inversion).

---

<a id="MOD-007"></a>

## ✅ Chromium Patches Shape the Graph

**Prefer `chromium_src` overrides and plaster rewrites that add a dep on a
narrow Brave headers target, not on `//brave/browser`.** An upstream file
including `brave/browser/foo.h` forces the upstream target to depend on whatever
owns that header. Put the header in a small target so the dep adds one edge
instead of a cycle. `gn check` does not see includes made from `chromium_src`
files, so a missing dep shows up only at link time.

---

<a id="MOD-008"></a>

## ✅ One Small, Mechanical CL Per Target

- One target or one tightly related group per CL (about 30 files at most).
- Do not mix a move with a behaviour change.
- When a CL leaves a target with no `allow_circular_includes_from` entries, the
  same CL removes the key from that target and the target from
  `circular_includes_brave.gni`.
- Demote transitional `public_deps` to `deps` in a follow-up, after consumers
  have direct deps. A demotion can pass `gn check` and still fail at link time;
  build before uploading.
- Remember platform-only consumers (`.mm`, `is_win`, `is_android`) are invisible
  to a Linux `gn check`.

---

<a id="MOD-009"></a>

## ✅ Prefer `@ServiceImpl` Over Compiling New Java Into `chrome_java`

**When new Brave helper or feature Java code needs
`//chrome/android:chrome_java` and is also called from code compiled into
`chrome_java` (including patched upstream classes), prefer inverting the
dependency with `ServiceLoaderUtil` and `@ServiceImpl` over adding the file to
`brave_java_sources`.** Java has no equivalent of
`allow_circular_includes_from`: javac compiles each target against the jars of
its deps, so a GN cycle cannot build. Compiling the file into `chrome_java`
avoids the cycle but grows the monolith and hides the dependency.

1. Put an interface in a small target that does not depend on `chrome_java`, and
   add that target to `brave_chrome_java_deps`. Callers in `chrome_java` look up
   the implementation with `ServiceLoaderUtil.maybeCreate()`.
2. Put the implementation in a separate target that depends on `chrome_java`,
   annotate it with `@ServiceImpl(TheInterface.class)`, and add the target to
   `brave_chrome_all_java_deps` (deps of `//chrome/android:chrome_all_java`).
   **NEVER add a target that depends on `chrome_java` to
   `brave_chrome_java_deps`**; that is a cycle and will not build.

```gn
# ❌ WRONG - compile new feature logic into chrome_java to dodge the cycle
# browser/my_feature/android/java_sources.gni (appended to brave_java_sources)
brave_my_feature_java_sources = [ "../../brave/browser/my_feature/android/java/src/org/chromium/chrome/browser/my_feature/MyFeatureTiles.java" ]
```

```gn
# ✅ CORRECT - interface below chrome_java, implementation above it
# browser/my_feature/android/BUILD.gn
android_library("public_java") {
  sources = [ "java/src/org/chromium/chrome/browser/my_feature/MyFeatureTilesDelegate.java" ]
  deps = [
    "//base:service_loader_java",
    "//build/android:build_java",
  ]
}

android_library("java") {
  sources = [ "java/src/org/chromium/chrome/browser/my_feature/MyFeatureTilesDelegateImpl.java" ]
  deps = [
    ":public_java",
    "//build/android:build_java",
    "//chrome/android:chrome_java",
  ]
}

# build/android/config.gni (after the existing list definitions)
brave_chrome_java_deps += [ "//brave/browser/my_feature/android:public_java" ]
brave_chrome_all_java_deps += [ "//brave/browser/my_feature/android:java" ]
```

```java
// MyFeatureTilesDelegate.java (:public_java)
@NullMarked
public interface MyFeatureTilesDelegate {
    static @Nullable MyFeatureTilesDelegate getInstance() {
        return ServiceLoaderUtil.maybeCreate(MyFeatureTilesDelegate.class);
    }

    void addTo(ViewGroup parent);
}

// MyFeatureTilesDelegateImpl.java (:java) - may use any chrome_java class
@ServiceImpl(MyFeatureTilesDelegate.class)
@NullMarked
public class MyFeatureTilesDelegateImpl implements MyFeatureTilesDelegate {
    @Override
    public void addTo(ViewGroup parent) { ... }
}

// Caller in chrome_java (e.g. a patched upstream class)
MyFeatureTilesDelegate delegate = MyFeatureTilesDelegate.getInstance();
if (delegate != null) {
    delegate.addTo(parent);
}
```

- The interface's signatures MUST NOT use types from `chrome_java`. Pass
  lower-level types (`View`, `ViewGroup`, `Context`, callbacks) instead.
- The `@ServiceImpl` class must be public with a public no-arg constructor, and
  each interface must have exactly one implementation in the build.
- `maybeCreate()` returns `null` when no implementation is in the build, so
  callers must handle `null`. Test targets find the implementation only if they
  depend on its target; otherwise inject one with
  `ServiceLoaderUtil.setInstanceForTesting()`.
- R8 replaces the lookup with a direct constructor call (or `null`) in release
  builds, so there is no reflection cost.

Upstream uses this pattern to keep modularized code from depending on
`chrome_java`: the `PrintingDelegate` interface lives in the small
`//chrome/browser/printing/android:java` target, `PrintingDelegateImpl` in
`chrome_java` is annotated with `@ServiceImpl`, and callers look it up with
`ServiceLoaderUtil`.

**Exception: NEVER flag Brave subclasses of upstream `chrome_java` classes (e.g.
`BraveActivity`, `BraveBookmarkActivity`) that are swapped in by bytecode
rewriting or patches.** These replace upstream classes and must be compiled into
`chrome_java` through `brave_java_sources`.

**Fallback:** when the interface cannot avoid upstream `chrome_java` types (for
example, a method that takes upstream tile or layout classes) and redesigning
around lower-level types is not practical, adding the file to
`brave_java_sources` is acceptable. Add a comment in the `.gni` naming the cycle
so it can be untangled later.
