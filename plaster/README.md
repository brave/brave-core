# plaster (prototype)

Prototype of the design in
[`docs/plaster_starlark_design.md`](../docs/plaster_starlark_design.md),
independent of `tools/cr/plaster.py`. It is a standalone Cargo crate, built
with the Rust toolchain that Chromium ships, and runs the ast-grep binary
vendored in `third_party/ast-grep`:

```sh
export PATH="$(realpath ../../third_party/rust-toolchain/bin):$PATH"
cargo test
cargo run -- patch testdata/rewrite ../..
cargo run -- explain testdata/rewrite base/test/launcher/test_launcher.h
```

`patch` evaluates every `.star` file under the rewrite directory, builds the
graph of their declarations, applies it to the checkout's pristine upstream
(`git show HEAD:`) and prints the patches. For `test_launcher.h` the patch is
byte-identical to `patches/base-test-launcher-test_launcher.h.patch`.
`explain` prints the ast-grep rules resolving a file runs, to replay with
`ast-grep scan`.

## Invariants are graph checks

Evaluation is pure: a `.star` file evaluates to frozen declarations, and
patches are a function of the declarations and upstream. Every invariant is a
check in `graph.rs`, on one of two graphs:

- **The declaration graph**, built from every plaster file: one plaster per
  file, unique keys, valid nesting. Scopes an action depends on are implied
  (`friend` needs the type's `private:` section), so they are checked like
  declared ones.
- **The resolved graph**: resolving a file only records, on the graph, the
  spans each scope matched and the edits each owns. The check then requires
  every scope to match exactly once inside its parent (or be created by an
  edit), no two scopes to be the same construct, edits to stay inside their
  scope, and edits not to overlap or change nothing. Every violation is
  reported, and only the outermost unmatched scope.

The vocabulary (`cxx.rs`) never validates anything itself.

| Module | Role | Depends on |
|---|---|---|
| `decl` | declarations, independent of Starlark | – |
| `declare` | evaluate `.star` files | `decl` |
| `graph` | the graph, and every invariant | `decl` |
| `edit` | apply checked edits; indentation | `graph` |
| `cxx` | C++ rules, bindings and edits | `graph`, `edit`, `ast_grep` |
| `ast_grep` | run the vendored ast-grep | – |
| `patch` | read upstream, diff | – |

## Tests

`tests/golden.rs` runs the cases in the flat directory `testdata/cases/`,
in the manner of gn's format tests. A case is every file whose name starts
with `<case>.`, and each case is its own graph:

- `<case>.h.star`: a plaster file, for the upstream file `<case>.h`;
- `<case>.h`: the pristine upstream it edits;
- `<case>.expected.h`: the golden edited source;
- `<case>.errors.expected.txt`: the golden errors, when the case fails.

```sh
cargo test --test golden                  # all cases
cargo test --test golden missing          # cases whose name contains `missing`
PLASTER_REGEN=1 cargo test --test golden  # rewrite the goldens
```

`tests/tree.rs` checks the real tree: applying `testdata/rewrite/`
reproduces the committed patches.
