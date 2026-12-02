# Test isolates

A test isolate is a self-contained archive with gtest-based test binaries, their
runtime dependencies and a runner, to run tests on macOS and Windows hosts
without a checkout or a build.

- [`generator/`](generator) creates isolates (on Linux and macOS; requires GNU
  `tar` and `pixz`).
- [`runner/`](runner) is copied into isolates and runs their tests.

## Creating an isolate

```sh
pnpm test <test>[,<test>...] [build_config] --isolate=<file>.tar.xz [test args...]
```

`<test>` is a test target or a test group, by name or gn label. Groups that
write `<out_dir>/<group>.json`, such as `brave_all_tests` and
`chromium_all_tests` (see [`brave/BUILD.gn`](../../BUILD.gn)), are expanded into
their tests. Test args are stored in the isolate. `--isolate_data_dir=<name>`
sets the name of the data directory (`data` by default).

## Archive layout

```
run.mts                   Entrypoint.
manifest.json             Manifest of the suites to run.
runner/...                The runner.
data/src/...              Test binaries and their runtime dependencies, at
                          their paths in the checkout. The directory name is
                          set by --isolate_data_dir.
```

## Running an isolate

```sh
tar -xJf tests.tar.xz
node run.mts [--suite <name>] [--] [test args...]
```

Requires Node.js with native TypeScript support. The entrypoint defaults
`--manifest` to `manifest.json` next to `run.mts`, then runs the suites one by
one, with the stored args followed by the given ones. Pass `--suite <name>` to
run only a single suite or test group from the manifest, and `--` to stop runner
option parsing before forwarding remaining arguments. It stops at the first
failing suite and exits with its exit code.

## Runner constraints

The runner runs without `node_modules`, so it may only use Node.js built-ins
(enforced by `runner/tsconfig.json` and ESLint) and erasable TypeScript syntax.
Its tests use the Node.js test runner, so they execute under native Node.js
TypeScript execution without Jest or `node_modules` dependencies:

```sh
node --test build/isolate/runner/*.test.ts
```
