# plaster (prototype)

Prototype of the design in
[`docs/plaster_starlark_design.md`](../../docs/plaster_starlark_design.md),
independent of `tools/cr/plaster.py`. It is a standalone Cargo crate, built with
the Rust toolchain that Chromium ships, and runs the ast-grep binary vendored in
`brave/third_party/ast-grep`.

`brave/tools/plaster/run_plaster.py` builds it and runs it, from the checkout
root, as `tools/crates/run_gnrt.py` runs gnrt: in release mode, with Chromium's
Rust toolchain, its target and cargo home directories under `out/plaster`.
Arguments it does not take are plaster's:

```sh
brave/tools/plaster/run_plaster.py apply brave/rewrite/base/foo.cc.star
brave/tools/plaster/run_plaster.py apply --check --all
brave/tools/plaster/run_plaster.py help
brave/tools/plaster/run_plaster.py help cxx.function
brave/tools/plaster/run_plaster.py try plaster.star upstream.cc
brave/tools/plaster/run_plaster.py patch brave/tools/plaster/testdata/rewrite .
brave/tools/plaster/run_plaster.py explain brave/tools/plaster/testdata/rewrite base/test/launcher/test_launcher.h
brave/tools/plaster/run_plaster.py replay brave/rewrite . /tmp/replay.tsv
brave/tools/plaster/run_plaster.py convert brave/rewrite /tmp/converted
```

The tests run with cargo in the crate's directory:

```sh
cd brave/tools/plaster
export PATH="$(realpath ../../../third_party/rust-toolchain/bin):$PATH"
cargo test
```

`apply` applies `.star` plasters under brave-core's `rewrite/` as
`tools/cr/plaster.py` applies YAML ones: it writes each one's edited source, its
patch under `patches/`, and its `.patchinfo`, each only when its content
changes, the patch diffed with `plaster.py`'s attributes so both tools write the
same bytes. It applies the plasters named, or every one with `--all`, and
nothing without either. With `--check` it writes nothing, and exits with 2 if
any plaster's source or patch would change. `plaster.py` runs it for the `.star`
plasters it finds.

`help` lists every scope, action and helper a plaster can call, by namespace,
with its summary; `help NAMESPACE` lists one namespace, and `help NAME` shows
one in full: its arguments, what each does, and examples. It renders for a
terminal, with code highlighted, and prints Markdown when piped. The help is the
doc comment of the function declaring each one under `src/declare/`, and the
tests require every one to have a summary, each of its arguments described, and
examples that build as plasters, and that each shows the diff it makes on a
piece of upstream code. `try` prints that diff for any plaster and file: the
language is the file's.

`help --markdown` prints the whole reference as one Markdown document, checked
in as [`docs/reference.md`](docs/reference.md); a test fails when it is stale,
and `PLASTER_REGEN=1 cargo test` regenerates it.

`patch` evaluates every `.star` file under the rewrite directory, builds the
graph of their declarations, applies it to the checkout's pristine upstream
(`git show HEAD:`) and prints the patches. For `test_launcher.h` the patch is
byte-identical to `patches/base-test-launcher-test_launcher.h.patch`. `explain`
prints the ast-grep rules resolving a file runs, to replay with `ast-grep scan`.

## Replaying the tree

`replay` converts every YAML plaster under `rewrite/` to `.star` (for the
rewriters there is vocabulary for), applies it alone to pristine upstream, and
compares the patch with the committed one. Files in the repositories
`patches/.repositories.cfg` lists are read from those repositories, and compared
with their patches under `patches/<repository>/`. It prints, per rewriter, how
many plasters come out identical, different, failed or unsupported, and writes
every file's outcome to the report. `convert` writes the converted `.star`
files, to read or apply by hand. Converted files are formatted with
`lucicfg fmt`, as `git cl format` formats `.star` files, so `lucicfg` from
depot_tools must be on `PATH`.

Converted so far: `regex` (from Python `re` syntax), `add_after_line`,
`add_before_line`, `add_at_end_of_the_file`, `rename_class`, `make_virtual`,
`add_friend`, `drop_final`, `add_to_protected`, `add_to_public`,
`preempt_function_impl`, `set_feature_flag_default_state`, `add_include`,
`add_after_includes`, `add_enum_entries`, `after_function_impl`, the `blank_*`
flags, `inline_chromium_src_override`, `drop_custom_element_registration`, the
TypeScript `add_import`, `set_blink_runtime_enabled_feature_state`, and for GN,
`add_literal_to_list`, `add_import`, `append_to_target`,
`add_literal_to_variable`, `insert_into_list`, `set_attribute` and
`remove_attribute`. The last three ran through `gn edit`; the prototype
reproduces its result (`gn format`'s list sorting and line breaking, the style
guide's attribute order) with ast-grep, without running `gn`, but not its
re-formatting of the rest of the file.

Given upstream (replay reads it, and `convert` takes the checkout as a third
argument), a C++ regex is scoped to the function, or else the class, it matches
only within; a Java regex to the method, or else the type, nested in the types
holding it; and a TypeScript regex to the method, within its class, or else the
class or function, as is a Python one: when that definition's name binds it
alone, among its siblings for Java, TypeScript and Python, and the regex matches
its text alone as it does the whole file's, so a lookahead past its end leaves
it unscoped. Scoped, a regex can no longer match elsewhere as the file changes
upstream.

A literal GN regex rewriting an `if`'s condition becomes `gn.condition`, with
`add_and` or `add_or` where it only extends the condition, and one declaring a
target with another call becomes `retype`, when upstream's `if`s and targets
match it as the regex does. Other GN regexes are scoped to the target, or else
the template, whose body they match only within.

YAML substitutions run on each other's output, while `.star` scopes match
pristine upstream, so substitutions on one class merge into one `cxx.type`, a
class named by its renamed spelling is mapped back to its upstream name, and a
class only renamed becomes `cxx.name`. A YAML plaster whose substitutions depend
on each other's output is rejected by the graph (overlapping edits, or a scope
matching renamed text) and needs converting by hand.

The three `blank_*` flags need no conversion: C++ scopes are always matched
against a copy of upstream with the macros tree-sitter cannot parse (export
macros, conditionals, macros next to string literals, Views metadata macros)
blanked byte for byte, so offsets into it are offsets into upstream, which edits
read.

Indentation always comes from upstream: a prologue is aligned with the function
body's first statement. Where a YAML plaster's fixed indentation misplaced code,
the replay reports the patch as "whitespace only" rather than identical: the
files the two patches produce differ in whitespace alone.

## Invariants are graph checks

Evaluation is pure: a `.star` file evaluates to frozen declarations, and patches
are a function of the declarations and upstream. Every invariant is a check in
`graph.rs`, on one of two graphs:

- **The declaration graph**, built from every plaster file: one plaster per
  file, unique keys, valid nesting, only the vocabulary of the file's language
  (regexes go anywhere), and a description on every call that edits. Scopes an
  action depends on are implied (`friend` needs the type's `private:` section),
  so they are checked like declared ones.
- **The resolved graph**: resolving a file only records, on the graph, the spans
  each scope matched and the edits each owns. The check then requires every
  scope to match exactly once inside its parent (or be created by an edit), no
  two scopes to be the same construct, edits to stay inside their scope, edits
  not to overlap or change nothing, and every action of a matched scope to have
  made an edit. Every violation is reported, and only the outermost unmatched
  scope.

The vocabulary (`lang/`, `text.rs`, `shared.rs`) never validates anything
itself: what keeps an action from applying (a header already included, a list
only a conditional assigns) is recorded as a conflict, which the check reports.

Where one action's values depend on each other's placement (a second include
joining the group a first one opened), they are placed in turn against the text
the earlier ones left, but recorded as insertions into pristine upstream, so the
graph checks them like any other edit.

## Descriptions

What a call edits, and why, is the comment directly above it, without a blank
line between. The engine reads it from the file, since Starlark keeps no
comments, and building the graph fails for a call carrying actions that has
none; a call only holding other scopes needs none. The converter writes each
YAML substitution's description above the calls it becomes, joining the
descriptions of substitutions merged into one call as paragraphs.

```py
java.type("BottomBarCoordinator",
    # Instantiate Brave's bottom bar button manager.
    #
    # BraveBottomBarButtonManager makes Brave's search accelerator the centre
    # button, in place of upstream's new tab button.
    java.construction("BottomBarButtonManager", replace = "BraveBottomBarButtonManager"),
)
```

## Regexes

A regex is the fallback matcher, and is scoped like everything else: it only
searches the pristine text of its enclosing scope, or the whole file at the top
level, and its matches are graph bindings, checked against `expect`.

```py
cxx.type("Foo",
    re.match(re.pattern(r"kOld(\w)"), replace = "kNew${1}", expect = 2),
)
re.match(re.literal("IDS_OLD"), replace = "IDS_NEW", expect = "1+")
```

Patterns use the syntax of Rust's `regex` crate (`dotall`, `multiline`; `$name`
and `${1}` in replacements), or of `fancy-regex` with `fancy = True` for
lookaround and backreferences. They are compiled when the plaster file is
evaluated. Files without vocabulary, such as `.java`, can already be edited with
regexes.

## Architecture

Applying plasters is a pipeline of stages, each producing a type of its own that
only the next stage takes:

1. `declare::evaluate` evaluates a `.star` file to `Decl`s: each scope, its
   `Action`s and its `Qualifier`, and the `Origin` of its call.
2. `Graph::build` makes the graph of every file's declarations and checks the
   declaration invariants.
3. Resolving an upstream file records a `Resolution` on its nodes: the spans
   each scope binds, the `Edit`s each `ActionId` makes, and the `Conflict`s that
   keep an action from applying. The file's language backend binds its scopes
   and plans its actions through `resolver::run`, which plans the `Statement`
   and `Elements` actions itself from what the backend finds; `text` then binds
   text scopes and regexes, and `shared` plans the `Shared` actions, both on a
   `Resolver` resumed from the backend's resolution.
4. `edit::place_moves` places the moves, giving a `Placed` resolution.
5. `Graph::check` checks every invariant of the placed resolution, giving the
   `Checked` edits, which `edit::apply` applies.

A backend implements `Backend`: how it binds a scope, the statement a scope is
or is in, the list a scope holds, and its own actions. `Resolver` holds what
every backend shares: the rule matches, the bindings, and the edits and
conflicts recorded so far. Spans of upstream text are `Span`s, and code a
plaster inserts on lines of its own is `Code`, which takes the indentation of
where it goes.

The table leaves out the modules nearly every module uses: `span`, `lines`,
`language` and `conflict`.

| Module        | Role                                                                       | Depends on                     |
| ------------- | -------------------------------------------------------------------------- | ------------------------------ |
| `span`        | byte spans of upstream text, which bindings and edits record               | –                              |
| `lines`       | lines of text: their starts, ends and indentation                          | –                              |
| `language`    | the languages, and what matching their files needs                         | `lang::cxx::blank`             |
| `conflict`    | what upstream can hold that keeps an action from applying                  | –                              |
| `decl`        | declarations, independent of Starlark, and the code they insert            | –                              |
| `declare`     | evaluate `.star` files: the registry, and a module per namespace           | `decl`, `code`, `text`         |
| `help`        | the reference, from the doc comments in `declare`                          | `declare`                      |
| `graph`       | the graph of declarations, and every invariant, as checks on it            | `decl`                         |
| `resolver`    | scopes bound to rule matches, edits, and the statement and list actions    | `graph`, `code`, `ast_grep`    |
| `code`        | edits to statements, lists and conditions that read alike across languages | `decl`                         |
| `text`        | text scopes and regexes: bindings and edits                                | `resolver`                     |
| `shared`      | the actions every language shares, once its scopes are bound               | `resolver`, `code`, `ast_grep` |
| `edit`        | apply checked edits, and moves                                             | `graph`                        |
| `sequence`    | values placed in turn, recorded against upstream                           | `graph`                        |
| `lang`        | each language's backend: its rules, bindings and own actions               | `resolver`, `code`, `ast_grep` |
| `lang::cxx`   | C++, with its macro blanking, preprocessor and `#include` placement        | `lang::cases`, `sequence`      |
| `lang::gn`    | GN, with `gn format`'s list sorting                                        | `sequence`                     |
| `lang::cases` | switch cases, as C++ and Java write them                                   | `ast_grep`, `code`             |
| `ast_grep`    | run the vendored ast-grep                                                  | –                              |
| `patch`       | read upstream, diff                                                        | –                              |
| `checkout`    | apply `.star` plasters to brave-core: sources, patches and `.patchinfo`    | `patch`, `graph`               |
| `convert`     | YAML plasters to `.star`                                                   | `ast_grep`, `code`             |
| `replay`      | convert and apply the tree, compare patches                                | everything                     |

## Tests

`tests/golden.rs` runs the cases in the flat directory `testdata/cases/`, in the
manner of gn's format tests. A case is every file whose name starts with
`<case>.`, and each case is its own graph:

- `<case>.h.star`: a plaster file, for the upstream file `<case>.h`;
- or `<case>.h.yaml`: a YAML plaster, whose conversion is the golden
  `<case>.h.expected.star`, then applied like a `.star` file;
- `<case>.h`: the pristine upstream it edits;
- `<case>.expected.h`: the golden edited source;
- `<case>.errors.expected.txt`: the golden errors, when the case fails.

```sh
cargo test --test golden                  # all cases
cargo test --test golden missing          # cases whose name contains `missing`
PLASTER_REGEN=1 cargo test --test golden  # rewrite the goldens
```

`tests/tree.rs` checks the real tree: applying `testdata/rewrite/` reproduces
the committed patches, reporting every file that differs. It holds plasters
converted by hand: those whose YAML substitutions depend on each other's output,
and Java plasters, whose YAML is all regexes.
