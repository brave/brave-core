# plaster (prototype)

Prototype of the Starlark frontend described in
[`docs/plaster_starlark_design.md`](../docs/plaster_starlark_design.md). It is
a standalone Cargo crate, built with the Rust toolchain that Chromium ships:

```sh
export PATH="$(realpath ../../third_party/rust-toolchain/bin):$PATH"
cargo test
cargo run -- eval examples/hello.star
```
