# plaster (prototype)

Prototype of the design in
[`docs/plaster_starlark_design.md`](../docs/plaster_starlark_design.md),
independent of `tools/cr/plaster.py`. It is a standalone Cargo crate, built
with the Rust toolchain that Chromium ships, and runs the ast-grep binary
vendored in `third_party/ast-grep`:

```sh
export PATH="$(realpath ../../third_party/rust-toolchain/bin):$PATH"
cargo test
cargo run -- generate testdata/rewrite testdata/generated
cargo run -- generate --check testdata/rewrite testdata/generated
cargo run -- patch testdata/generated/base/test/launcher/test_launcher.h.yaml ../..
```

`generate` evaluates each `.star` file under `testdata/rewrite/` and writes
its lowered batch of ast-grep matchers and edits to `testdata/generated/`.
`patch` executes a generated batch against the checkout's pristine upstream
(`git show HEAD:`) and prints the patch, which for `test_launcher.h` is
byte-identical to `patches/base-test-launcher-test_launcher.h.patch`.

Modules depend on each other in one direction only:

| Module | Phase | Depends on |
|---|---|---|
| `decl` | declarations, independent of Starlark | – |
| `declare` | 1: evaluate `.star` files | `decl` |
| `batch` | the IR | – |
| `lower` | 3: declarations to a batch | `decl`, `batch` |
| `execute` | 4: run a batch with ast-grep | `batch` |
| `patch` | 5: read upstream, diff | – |

## Tests

`tests/golden.rs` runs every case under `testdata/cases/<case>/`, laid out
like the tree:

- `rewrite/<path>.star`: the plaster files;
- `upstream/<path>`: the pristine sources they edit;
- `expected/`: the golden edited sources, or `errors.txt` when a plaster
  fails.

```sh
cargo test --test golden              # all cases
cargo test --test golden missing      # cases whose name contains `missing`
PLASTER_REGEN=1 cargo test --test golden   # rewrite expected/ from the output
```

`tests/tree.rs` checks the real tree: that `testdata/generated/` is current,
and that executing it reproduces the committed patch.
