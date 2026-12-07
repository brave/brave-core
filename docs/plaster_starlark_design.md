# Plaster on Starlark: a declarative edit graph

Status: design discussion. Nothing here is implemented; every API shown is
hypothetical. This supersedes "Plaster: a scoped Starlark frontend".

## Summary

The first proposal treated Starlark as a better syntax for nested
substitutions. That undersells it. Starlark's value lies in its evaluation
model: hermetic, deterministic, single-assignment evaluation that *declares* a
graph of frozen nodes, which a separate engine then validates and acts upon.
Google uses it in exactly this way in Bazel, Buck2, lucicfg and Copybara, and
the GN team is in the middle of embedding it the same way (see "Lessons from
GN" below).

Applied to plaster, this turns a plaster file from a script of text edits into
a declaration of *intent*, which is compiled into an intermediate
representation (the edit graph) before any upstream file is touched. Once the
edits of all 1,205 plaster files exist as one graph, invariants that today
live in reviewers' heads, in prose `description:` fields, and in comments such
as "runs after the rename" become checks:

- every scope is declared once and resolves to exactly one upstream node;
- no two edits overlap, so order never matters;
- a symbol introduced in one file and used in another (a renamed class, an
  added enumerator, a new parameter) is consistent across all of them;
- mirrored definitions (a C++ enum and its TypeScript twin, a Java `@IntDef`
  and its `@interface` constants, a data type and its `static_assert` count)
  cannot drift apart.

The same runtime would also serve the infra configuration we have been writing
in Python that already imitates Starlark (the commit queue, Gerrit and builder
configs), so plaster need not carry the cost alone.

Execution is deliberately simple: resolving a file runs its scopes' matchers
against pristine upstream, either ast-grep rules (the default) or scoped
regexes (the fallback), and records on the graph the spans each scope
matched and the edits it owns. Every invariant is then a check on the graph;
the vocabulary validates nothing itself. There is no intermediate
representation between the graph and the edits, and nothing generated is
committed besides the patches. `gn edit` is dropped as a backend.

This document covers the model (phases and graphs), the invariants it allows,
the backends and resolution, what to adopt from lucicfg, Bazel and Copybara, the
engine's architecture, replacing the Lit mangler, a full vocabulary catalogue for C++, Objective-C++,
Java, TypeScript, Python, GN and the minor languages, and a mapping from
today's rewriters and regexes onto that vocabulary.

## Where we are

A snapshot of `rewrite/` at the time of writing:

- 1,205 plaster files and 2,439 substitutions, of which 882 are `regex:`.
- 380 files use regex only, 138 mix regex with other rewriters, and 687 use no
  regex.
- Target files: `.cc` 515, `.h` 276, `.gn` 178, `.java` 80, `.py` 45, `.gni`
  34, `.mm` 25, `.ts` 24, `.xml` 9, `.idl` 4, and a long tail (`.proto`,
  `.json5`, `.toml`, `.spec`, `.sh`, `.rs`, `DEPS`, ...).
- 28 rewriter keys across four backends: Python `re`, ast-grep rules in
  `rewriters.pyl`, regex macros, and `gn edit`. This proposal keeps two:
  ast-grep, and regex as the fallback.
- `.java`, `.xml`, `.idl`, `.proto` and the long tail have no namespace at
  all, so only `regex:` and the four line-anchored macros reach them. Java
  alone has 139 regex entries.

Measured on pristine upstream sources, regex matches have a median span of one
line, but 82 span 30 lines or more and 25 span more than 100; the largest
(`runtime_enabled_features.json5`) spans 8,031 lines. In a quarter of all
regex entries, more than 80% of the matched text exists only to *locate* the
edit, not to make it. 133 entries combine a name anchor with DOTALL `.*?`,
which is a function scope written by hand, and which nothing prevents from
running past the closing brace. 50 entries replay a captured indent; seven
regexes match nothing on pristine source and only work because an earlier
structured rewriter ran first.

## What the first proposal missed

1. **It is a compiler, not a script.** The first proposal executed nested
   scopes against the source. Here evaluation produces nodes and nothing
   else; resolution, checking and editing are later phases with their own error
   reporting. A plaster file can be validated without a Chromium checkout.
2. **The interesting invariants are between files.** A plaster file today is
   a closed world. In the tree, Brave's changes are features that cut across
   files: the AI Chat sync type touches 20 plaster files in five languages.
   Only a global graph can check those.
3. **Vocabulary comes from composition.** The question is not "which 40 new
   rewriters do we need" but "which scopes and which actions does each
   language have". Most missing rewriters are a known scope combined with a
   generic action.
4. **Determinism is a property of the runtime, not of discipline.** Freezing,
   the absence of mutable globals, and hermetic evaluation are guarantees of
   the interpreter. Today `infra/config` and `great_infra` enforce the same
   things with lints and conventions (see "Sharing a runtime").

## The model

### Phases

Plaster becomes a five-phase pipeline. Each phase has its own error class, and
each error carries a `.star` location; later phases add an upstream location.

| Phase | Input | Output | Needs upstream? | Fails on |
|---|---|---|---|---|
| 1. Evaluate | `.star` files | frozen declaration nodes per file | no | unknown kwargs, bad types, dialect violations, a scope adopted twice or never attached |
| 2. Finalise | all nodes | one frozen declaration graph | no | duplicate keys, invalid nesting, two plasters for one file, dangling symbol references, inconsistent cross-file declarations |
| 3. Resolve | graph + pristine upstream (git HEAD) | spans and edits recorded on the graph | yes | nothing: resolution only records what it finds |
| 4. Check | the resolved graph | – | yes | a scope matching nothing or more than once, a child outside its parent, two scopes on one construct, an edit outside its scope, overlapping or no-op edits |
| 5. Emit | edits | rewritten text and `.patch` files | yes | nothing new; output must match the committed patch under `check` |

Phases 1 and 2 are cheap and hermetic: presubmit can run them on every
changed `.star` file, and an editor integration can run them on each
keystroke, without a Chromium checkout. Phases 3 to 5 replace what
`plaster.py apply` does today. Patches, `.patchinfo` and `brockit` stay as
they are; the emitted output format does not change.

The whole pipeline is one pure function, `patches = emit(check(resolve(
finalise(evaluate(.star files)), upstream)))`. This is the lucicfg structure
(execute, check edges, run generators): plaster's "generator" resolves
against upstream and checks before it emits.

### The graphs

Five related graphs, each with a precise meaning.

**1. The declaration graph** (phase 1). One tree per upstream file, rooted at
a file node. Inner nodes are scopes; leaves are actions. A node's key is its
path from the root:

```
cxx://components/sync/base/user_selectable_type.h
  └─ enum:UserSelectableType
       └─ add_entries(["kAIChat"], last = "kLastType")
```

Nested calls build this tree bottom-up. A scope or action call inside
another scope returns an opaque, frozen *unattached node* that its parent
adopts; only a top-level call registers a node. A value that is still
unattached when the module freezes (for example, a scope assigned to a
constant and never used) is an error, in the way GN's Starlark integration
refuses to freeze an unexported rule. Nothing returned is modifiable, so
there is no `t = cxx.type(...)` followed by `t.edits.append(...)`.

Keys are made of `(kind, name)` pairs, as lucicfg's are, with the upstream
file as a leading namespace pair (`("@src", "chrome/browser/foo.h",
"cxx.type", "Foo", "cxx.method", "Bar")`) and private kinds (`_edit`) for
anonymous actions, so that messages print `cxx.method("foo.h:Foo/Bar")`. Two declarations
with the same key are an error unless they are identical (lucicfg's
idempotent nodes), which removes "where else is this class patched?" as a
question.

**2. The symbol graph** (phase 2). Actions that introduce names *export*
symbols; actions that use them *import* symbols. Exports are derived, never
written by hand:

| Action | Exports |
|---|---|
| `rename = "X_ChromiumImpl"` on a type | `cxx.type:X_ChromiumImpl`; demotes `cxx.type:X` to "provided by Brave" |
| `add_entries` on an enum | one `enumerator` per entry, with its position |
| `add_parameter` on a function | a new signature for that function key |
| `make_virtual` on a method | `cxx.virtual:Class::Method` |
| `prepend` or `append` on a section, with a declaration | the member's name, in its section |
| `add_entries` on a `java.intdef` | the constant and its ordinal |

Symbols are graph nodes of their own, as lucicfg's `builder_ref` nodes are.
An export adds an edge from a symbol node to its declaration; an import adds
a *titled* edge (`"imports"`, `"mirrors"`, `"befriends"`) from the importing
node to the symbol node. Edges may be added before the node they point at
exists, so file order never matters, and finalisation reports every edge to
an undeclared symbol at once, with the trace of the import site. Each export
registers two symbol nodes: a short one (`UserSelectableType::kAIChat`),
which several exports may share, and a fully qualified one
(`syncer::UserSelectableType::kAIChat`), which is unique. An import that
names a short symbol with more than one export is reported as ambiguous,
listing the candidates, rather than resolved to the first.

Imports arise from actions that reference a symbol structurally:
the labels of an `add_case` snippet (`case UserSelectableType::kAIChat:`), `mirror(...)`,
`friend = "class TestLauncher"`, a `.cc` definition scope named
`TestLauncher_ChromiumImpl::OnTestFinished`. Finalising the graph checks that
every import resolves to exactly one export, either in another plaster or (in
phase 4) in upstream itself. This is lucicfg's `DanglingEdgeError`, applied to
source symbols.

**3. The resolved graph** (phase 3). Resolving a file runs every matcher of
its scopes against the pristine file in one ast-grep scan, and records two
kinds of fact on the graph: each scope node's bindings, the spans it
matched within its parent's, and edit nodes, each owned by a scope, with
the span it replaces (empty for an insertion) and the scope it must stay
within. Every match is made against pristine upstream, never against the
output of another edit. That single rule eliminates the seven
order-dependent regexes and every "targets the already-renamed class"
comment. Renames rewrite only upstream tokens, never inserted text;
indentation is read from upstream at the edit's position, never captured.
Resolution may look at what upstream contains to choose an edit (open a
`protected:` section only if there is none), but never decides whether
what it found is acceptable.

**4. The checks** (phase 4). Every invariant is a check on the resolved
graph, and every violation in every file is reported together, with the
`.star` location of the scope involved. Scopes an action depends on but no
plaster declares are implied: `friend` needs the type's `private:`
section, so the graph gains an implied, required `cxx.section(cxx.PRIVATE)`
node, and its absence is reported like a declared scope's. A scope an edit
may create (`protected:` with `prepend` or `append`) may be unbound only if an edit
actually creates it. Only the outermost unmatched scope is reported, since
its children cannot match without it.

**5. The output graph** (phase 5). Upstream file → plaster file → patch file,
with the repository mapping from `patches/.repositories.cfg`. This is what
`PlasterTarget.resolve` computes today; making it a graph lets `check` report
a stale patch, a patch without a plaster, and a plaster without an upstream
file in one pass (the last is brave-browser#46880).

### Files, ownership and cross-file references

Plaster files keep mirroring upstream paths, one `.star` per upstream file,
because `brockit` and the patch mapping depend on it, and because "the plaster
for this file" should remain a lookup, not a search. A file declares only
nodes rooted in its own upstream file; the file node is implicit and cannot be
named. Cross-file links are made only through the symbol graph, never by one
file editing another.

A feature that spans files is therefore visible in two ways: by grepping for
its symbols (unchanged from today) and by asking the engine for the connected
component of a symbol (`plaster graph --symbol UserSelectableType::kAIChat`),
which lists every plaster that exports or imports it.

## Invariants

The heart of the proposal: what can be enforced, at which phase, and how it
is handled today.

| Invariant | Phase | Today |
|---|---|---|
| Every attribute has the right type; required attributes are present; exclusive ones are not combined (`code` xor `return_if`) | 1 | Hand-written checks in each rewriter class |
| No computation in plaster files: no `def`, `lambda`, loops, top-level `if`, f-strings, string concatenation | 1 | n/a (YAML) |
| A plaster declares each scope once | 1 | Not checked; the same class can be targeted by many entries |
| Every call that edits states what it does and why | 2 | `description:` is required, but its form is convention |
| A plaster only edits its own upstream file | 1 | Implied by the path |
| Every symbol referenced across files is exported exactly once | 2 | Not checked; a typo surfaces at compile time or not at all |
| Declaration and definition change together (a parameter added in `.h` is added in `.cc`; a class renamed in `.h` is renamed in the `.cc` definitions) | 2 | Not checked; two plasters must agree by hand (`tab_strip_model.{h,cc}`, `device_info.{h,cc}`) |
| A mirrored enum has the same entries and ordinals in each language | 2 + 4 | Not checked; `sync_browser_proxy.ts` hard-codes `AI_CHAT = 14` while the C++ entry is appended without a fixed value |
| Counts that depend on added entries agree (`kMaxValue`, `NUM_ENTRIES`, `static_assert(N == GetNumDataTypes())`, `LAST_USER_DATA_TYPE`) | 2 + 4 | Separate regexes, each with an explanatory paragraph |
| A switch over an extended enum handles the new entry wherever upstream has no `default:` | 4 (a query per switch) | Caught only by `-Wswitch` at compile time, on the platforms built |
| A `.gni` variable named in a GN plaster is defined by the imported Brave `.gni` | 4 (a query on the Brave file) | Caught by `gn gen` only |
| Every scope matches exactly once in its parent | 4 | Regexes take the first match silently; `count:` is a number with a comment |
| No two edits overlap; order is irrelevant | 4 | Edits are cumulative, and order is meaningful |
| An edit stays within its scope's span | 4 | `.*?` under DOTALL can overrun |
| Evaluation is hermetic and reproducible | 1–2 | YAML is hermetic; `rewriters.pyl` is `literal_eval`'d, also hermetic |

Three of these deserve emphasis, because they are the case for a graph rather
than for better syntax.

**Mirrored definitions.** The AI Chat sync type declares the same concept in
`user_selectable_type.h` (C++ enum), `sync_browser_proxy.ts` (TypeScript
enum, with `LINT.IfChange`), `data_type.h` (two enums, one with a histogram
value computed by a captured `\2 + 1`), `proto_visitors.h` (a `static_assert`
bump) and `entity_specifics.proto` (field number `10000001`). Today each one
is a regex, and their agreement is a matter of prose. In the graph:

```py
# components/sync/base/user_selectable_type.h.star
cxx.enum("UserSelectableType",
    # Brave's AI Chat conversations sync as their own selectable type.
    add_entries = ["kAIChat"],
    last = "kLastType",
)
```

```py
# chrome/browser/resources/settings_shared/people_page/sync_browser_proxy.ts.star
ts.enum("UserSelectableType",
    # Mirrors the C++ enum (LINT.IfChange upstream).
    add_entries = [mirror("cxx:UserSelectableType::kAIChat", "AI_CHAT")],
)
```

`mirror()` imports the C++ enumerator. Resolving the C++ file records the
enumerator's ordinal on the graph (its position in the pristine enum, plus
the entries inserted before `kLastType`), and the TypeScript entry writes
`AI_CHAT = <ordinal>`, or fails if
the TypeScript enum's existing ordinals do not already agree with the C++
ones. Upstream adding a type no longer silently breaks the mirror.

**Declaration and definition.** `TabStripModel::DetermineNewSelectedIndex`
gains a parameter in `tab_strip_model.h`, and the `.cc` repeats it, again with
a regex, and two more regexes thread it through lambda captures. With
`add_parameter` exporting a signature, the `.cc` plaster's
`cxx.function("TabStripModel::DetermineNewSelectedIndex", ...)` scope must
either declare the same parameter or the finalise step fails with both
locations.

**Order independence.** The rule that every scope binds against pristine
upstream is only enforceable if every matcher of a file runs before any
edit is applied, which resolving in one scan makes structural. Today
`add_friend` and `rename_class` produce text that later regexes match;
under this model every matcher, regex or ast-grep, sees upstream text only, and an edit
that needs the renamed name refers to the *upstream* name, which is the only
one that exists when matching.

## Dialect and file kinds

Starlark-rust lets the host choose a `Dialect` and the set of globals. Two
file kinds, expressed as starlark-rust `Dialect` fields (the right-hand
column is `Dialect::Standard`'s default):

| `Dialect` field | Plaster files (`rewrite/**/*.star`) | Library files (`tools/plaster/lib/*.star`) | `Standard` |
|---|---|---|---|
| `enable_def` | `false` | `true` | `true` |
| `enable_lambda` | `false` | `false` | `true` |
| `enable_top_level_stmt` (top-level `if`/`for`) | `false` | `false` | `false` |
| `enable_f_strings` | `false` | `true` | `false` |
| `enable_load` | `true` (library files and constant modules only) | `true` | `true` |
| `enable_load_reexport` | `false` | `false` | `true` |
| `enable_types` | `Disable` | `Enable` (runtime-checked annotations) | `Disable` |
| `enable_keyword_only_arguments` | `false` | `true` | `false` |

Only three of these depart from the standard dialect for plaster files:
`def` and `lambda` off, and load re-export off, so every symbol a plaster
file uses is loaded from the module that defines it. "No top-level
`if`/`for`" is already the Starlark specification's rule, and also the
restriction Bazel places on BUILD files, which likewise forbid `def`.

Globals: plaster files see `cxx`, `java`, `ts`, `py`, `gn`, `xml`, ... and
the helpers; library files additionally see `plaster.macro()`.

String concatenation, `%` formatting and comprehensions cannot be switched
off by the dialect. A syntax-tree lint in phase 1 rejects them in plaster
files, which is precisely what `great_infra`'s purity lint
(`gerrit/snapshot.py:118-164`) does for the commit queue modules today, but
over the Starlark AST that the evaluator has already parsed. This keeps
plaster files greppable: `brave_settings_ts_files` appears literally in the
file that uses it.

The vocabulary itself is part of the engine (see "Why there is no IR").
Library files hold shared constants and compound vocabulary built from it,
as *macros* modelled on Bazel's symbolic macros: a macro has a typed attribute
schema, returns nothing, may not inspect sibling nodes, and may only declare
nodes under its own key path in the calling file. For example, a
`sync_data_type()` macro could declare the enumerator, the histogram entry
and the `static_assert` bump in `data_type.h` at once. Anything that needs
to see a whole file or the whole tree is not a macro but a check run after
finalisation (see "Lessons from lucicfg, Bazel and Copybara").

Hermeticity: the evaluator has no file, environment or clock access. The
only I/O is `load()`, served by the engine from the repository. No `print`
handler is installed in production.

Every call carrying actions requires a comment directly above it, without
a blank line between, saying what it does and why; a call only holding
other scopes needs none. Comments are kept rather than a `description =`
attribute, so that rationale reads as code commentary, and Starlark has no
decorators to attach one with. Starlark keeps no comments, so the engine
reads the comment above each call from the file, by the call's line, and
finalising the graph rejects a call without one: no separate lint is
needed, and errors can quote a call's description. Converted plasters keep
each YAML `description:` verbatim, those of substitutions merged into one
call joined as paragraphs.

## Backends and the IR

### Two backends, ast-grep first

Resolution uses exactly two kinds of matcher:

- **ast-grep matchers**, the default. Every scope in every language with a
  tree-sitter grammar matches with an ast-grep rule. Plaster already relies on
  ast-grep for every structured C++, GN, TypeScript, JSON5 and Python
  rewriter (`rewriters.pyl`'s `ast.matcher` entries), and ships
  `tree-sitter-gn` as a custom language (`third_party/ast-grep/*/sgconfig.yml`).
- **Regex matchers**, the fallback, for the cases where a syntax tree is the
  wrong tool: text inside string or regex literals, token families with
  captures, Jinja-templated files that no grammar parses, Objective-C
  constructs in `.mm` files, and the residue of irreducible edits. A regex
  matcher normally runs within the span of an ast-grep matcher, so it is
  scoped even when it is not structural. A file-wide regex is the last
  resort.

`gn edit` is dropped as a backend. Its three rewriters (`insert_into_list`,
`set_attribute`, `remove_attribute`; 49 entries) become ast-grep matchers
over `tree-sitter-gn`, like the rest of the GN vocabulary. This removes the
temporary `BUILD.gn` sandbox, the dependency on a newer `gn` binary
(the `package.json` override, brave.dev/b/58378), and the refusal to edit
conditional attributes. What `gn edit` provided is kept
explicitly: where upstream keeps a list sorted, resolution computes the
sorted insertion point from the list's elements.

Grammar coverage:

| Target | ast-grep language | Status | Regex needed for |
|---|---|---|---|
| `.cc`, `.h` | `cpp` | built in | string contents, irreducible rewrites |
| `.mm` | `cpp` | built in; Objective-C parses as errors | `@interface`, `@implementation`, selectors, `[X alloc]` |
| `.java` | `java` | built in | – |
| `.ts`, `.html.ts` | `typescript`, with `html` injected into `html` templates | built in; injection verified with the shipped ast-grep | – |
| `.html` | `html` | built in | – |
| `.js` | `javascript` | built in | – |
| `.py`, `DEPS`, `.spec`, `.pydeps` | `python` | built in | – |
| `.gn`, `.gni` | `gn` | custom, shipped | – |
| `.json5` | `javascript`, as `tools/cr/plaster.py` does: the top-level object parses as an expression | built in | a dedicated grammar, if comments or unquoted keys confuse it |
| `.xml` | `xml` | custom, to add | `AndroidManifest.xml` (Jinja) |
| `.proto` | `proto` | custom, to add | until added |
| `.idl` | `webidl` | custom, to add | until added |
| `.toml` | `toml` | custom, to add | until added |
| `.sh` | `bash` | built in | – |
| `.rs` | `rust` | built in | – |
| `.tmpl`, `.version`, `.txt` | – | none | always |

Adding a custom grammar is a `customLanguages` entry and a shared library,
as `tree-sitter-gn` already is. A grammar is worth adding once a language
has enough plasters to justify it; until then its vocabulary resolves with
regex matchers, and the plaster files do not change when the grammar arrives.

### Resolution

A scope kind, in the engine, knows two things: the matcher that finds its
construct within its parent's, and how its actions become edits once
matched. Resolving a file:

1. Builds the matchers of every scope of the file. A scope's rule is
   constrained to its parent with `inside: {matches: <parent>}`, so
   ast-grep itself does the narrowing; the rules share one `utils` map.
2. Runs them all against the pristine file in one pass: one `ast-grep scan`
   of the vendored binary, with each matcher an inline rule document.
3. Binds each scope node to the spans it matched inside its parent's
   bindings, and records the edits its actions make. A scoped regex runs
   over the pristine text of its scope's binding, with offsets translated
   back to the file.
4. Hands the resolved graph to the checks (phase 4), and only then applies
   the edits, sorted by offset, insertions at one offset in declaration
   order.

The edited file is not re-parsed to check that it is no worse than
upstream. Replaying the tree showed tree-sitter to be the wrong judge: it
reports new syntax errors for seven committed, working patches (macros in
C++, Objective-C in `.mm` files) and caught no real problem. A re-parse may
return as a warning.

`plaster explain FILE` prints the rules a file's resolution runs, as
ast-grep rule documents that can be replayed by hand with `ast-grep scan`.

### Why there is no IR

The graph could instead be lowered to a batch of matchers and edits per
file, committed under `generated/`, with the vocabulary written as Starlark
lowering rules. None of the properties this design is after depends on such
a step: purity comes from the dialect and freezing, the invariants from the
graph and its checks, order independence from matching pristine upstream
before any edit. Prototyping it showed what the boundary costs:

- Lowering cannot read upstream, so every choice that depends on upstream
  (open a section or append to it, insert in sorted position, extend an
  enum with or without a sentinel) had to be encoded as alternatives for
  the executor to pick between.
- The committed batches duplicated what review already gets from the
  committed patches, at the cost of a second schema and a freshness check
  over about 1,200 more files.
- Vocabulary written in Starlark needed complex Starlark values, frozen
  heaps shared between modules, and an IR API exposed to library files,
  which pays off only if people other than the engine's authors write
  vocabulary.

The internal matcher and edit types remain, as an implementation detail of
resolution.

### Matchers and regexes

Matchers are ast-grep rule objects, built by the engine; a raw ast-grep
rule is also available inside a scope for structural edits the vocabulary
does not name yet. Regexes are written with `re.literal("...")` or
`re.pattern(r"...")`, and are compiled when the plaster file is evaluated,
so an invalid regex is an evaluation error with a location. Named groups
replace `\1`; captured indentation (50 entries replay it today) and
tempered patterns that stop at a class end are never needed, because edits
take their indent from upstream and a regex only sees its scope's text.

The Rust engine uses the `regex` crate, whose guaranteed linear time suits
patterns applied to every upstream file, and `fancy-regex` only for
patterns that ask for lookaround or backreferences
(`re.pattern(..., fancy = True)`); ten entries use lookaround today.

In order of preference, a plaster file uses:

1. vocabulary (`cxx.function("X", prepend = ...)`);
2. a raw ast-grep rule inside a scope, for a structural edit the vocabulary
   does not yet name;
3. a scoped regex (`cxx.function("X", re.match(re.pattern(...), ...))`);
4. a file-wide regex.

A lint flags level 2 to 4 entries whose shape matches existing vocabulary;
repeated level 2 entries are the signal that a new vocabulary item is due.

## Lessons from lucicfg, Bazel and Copybara

All three are declarative Starlark tools. lucicfg (`~/dev/luci-go/lucicfg`)
is the closest structurally: a graph of keyed nodes, declared by rules,
consumed by generators. Bazel contributes the phase discipline, typed
macros and query tooling. Copybara is the closest in purpose: it uses
Starlark to describe source transformations, which makes it the nearest
prior art for plaster, and in places a warning.

### Adopted

| Mechanism | Source | Plaster |
|---|---|---|
| Phases with enforced access; graph mutation outside execution and graph queries before finalisation are runtime errors | lucicfg `graph.star:29`, `graph.go:343`; Bazel loading/analysis/execution | Each phase has its own globals and `Evaluator::extra` context. Plaster files may only declare; only resolution reads upstream, and only the checks judge what it found |
| Keys as `(kind, id)` paths with a leading namespace and private kinds | lucicfg `graph/key.go`, `common.star:73,243` | `("@src", path, "cxx.type", "Foo", ...)`; `_edit` for anonymous actions |
| References as titled edges, addable before their target; every dangling edge reported at finalisation with the reference's trace | lucicfg `graph.go:93-116, 263-345` | The symbol graph's import edges (`"imports"`, `"mirrors"`) |
| Short and full ref nodes; ambiguity reported with candidates | lucicfg `builder_ref.add`/`follow`, `common.star:249-283` | Short and qualified symbol nodes |
| Sentinel nodes for "at most one X per Y" | lucicfg `bucket.star:79-93` | At most one owner per upstream span; at most one `rename` per type |
| Typed macros: attribute schema, no return value, no peeking at siblings, names under the macro's own prefix | Bazel symbolic macros (`macro()`) | Library macros declare nodes only under their own key path |
| Finalisers: logic that needs to see everything runs after all declarations | Bazel `finalizer = True`; lucicfg generators | Cross-file checks run after finalisation, never inside a macro |
| One schema per rule, from which validation, defaults and documentation are derived | lucicfg's own TODO (`builder.star:254`) on duplicated validators; Bazel `attr.*` | A single schema per scope and action drives argument checking, error messages, generated reference documentation and editor completion |
| Non-fatal errors that accumulate, de-duplicated by trace, with `fail()` kept for malformed arguments | lucicfg `error.star`, `state.go:130` | All unmatched, ambiguous and overlapping matchers in a run are reported together |
| A traceback on every node and edge | lucicfg `CapturedStacktrace`; Bazel `generator_function` | Every graph node and edit carries its `.star` call stack: the plaster file line and any macro frame |
| A matcher or transform that changes nothing is an error | Copybara `noop_behavior`, `verify_match`; buildozer exit code 3 | `expect` defaults to exactly one match, and an edit whose result equals its input is an error; opting out is named and explicit |
| Experiments keyed by a bug, auto-enabled by a minimum version; a shipped behaviour is never changed in place | lucicfg `experiments.go`, `experiments.star` | Changes to a vocabulary item that would alter patches ship as experiments, so they can be rolled out per directory and their patch diffs reviewed in batches |
| A sandboxed package file declaring name, minimum version, lint checks and entry points | lucicfg `PACKAGE.star`, `pkg/pkgdef.go:190-258` | `rewrite/PACKAGE.star` pins the vocabulary version and the lint configuration for the tree |
| Golden tests in `.star` comment blocks (`# Expect configs:`, `# Expect errors like:`), traces normalised, regenerated by an environment variable; examples compared byte for byte | lucicfg `starlark_core_test.go`, `examples_test.go` | Golden cases laid out as small trees: `foo.h`, `foo.h.star`, `foo.expected.h` or `errors.expected.txt` side by side, regenerated by `PLASTER_REGEN=1` |
| Expected-failure tests of rule implementations | Bazel `analysistest` with `expect_failure` | Each scope kind is tested for its diagnostics as well as its output |
| Query tools per phase, and a differ for the action graph | Bazel `query`, `cquery`, `aquery`, `aquery_differ` | `plaster query` (declarations), `plaster query --finalised` (symbols), `plaster explain` (a file's ast-grep rules); replaying the tree's plasters shows that a vocabulary refactor leaves every patch unchanged |
| Memoisation keyed on content hashes, with change pruning | Bazel Skyframe | Resolution keyed on the file's declarations, the vocabulary version and the pristine upstream file. This replaces `needs_apply`'s mtimes |
| Lint with `+check`/`-check` sets and inline suppressions | buildifier `--warnings`, `# buildifier: disable=`; starlark-rust `AstModuleLint` | starlark-rust's lints plus plaster's own (string construction, a missing rationale comment, a file-wide regex, a regex where structured vocabulary exists); suppressions require a reason |
| Tracked files, with stale outputs deleted | lucicfg `tracked_files` | `plaster check` fails on a patch whose plaster was deleted (brave-browser#46880) |
| Structural selectors for build-file edits, batched per file | buildozer | Confirms dropping `gn edit`: GN operations select targets by name and kind and are batched with everything else |
| Formatting by buildifier | lucicfg `fmt`, Bazel | `plaster fmt` runs buildifier over `.star` files |

### Optional

| Mechanism | Source | Assessment |
|---|---|---|
| Semantic comparison in check mode | lucicfg `Datum.Compare` | Patches could compare equal modulo hunk offsets, avoiding churn on rebase. Useful, but byte equality is simpler and is what `brockit` expects today |
| Aspect-like checks over every node of a kind | Bazel aspects | Expressible as finalisation checks; worth a dedicated API only if checks multiply |
| Static type checking of library files | starlark-rust `AstModuleTypecheck` | Experimental and lossy; a lint, not a gate |
| Load visibility for library internals | Bazel `.bzl` `visibility()` | Worth adding once the vocabulary has internal helpers; `_`-prefixed names are already unloadable |
| An editor integration | `starlark_lsp` | The stock `starlark --lsp` does not know plaster's globals, so this needs a small plaster binary on top of `starlark_lsp`, fed from the schemas |

### Rejected

- **`lucicfg.var` and command-line variables.** Plaster's output must not
  depend on flags or on where in the tree a file is evaluated.
- **Rules that return keysets for callers to wire up.** lucicfg needs them
  because its entities are flat; plaster's scopes nest, so a child is
  adopted by its parent and never referenced by a returned key.
- **Copybara's `def` transforms with file access on `ctx`.** They are
  Copybara's escape hatch, and the reason its configurations cannot be
  analysed statically. Plaster's escape hatch is a scoped regex matcher,
  which remains declarative.
- **Copybara's reversibility check.** AST edits are not invertible in
  general. The cheaper property, that applying the emitted patch to pristine
  upstream reproduces the executed output, already holds by construction.

Copybara also confirms the gap plaster fills: apart from buildozer for
BUILD files, all of its transformations are text-based, scoped only by path
globs. Its `verify_match` and no-op handling exist because path-scoped
regexes drift with upstream; scoping regexes inside ast-grep matches
addresses the cause rather than detecting the symptom.

## Engine architecture

### Lessons from GN

`~/dev/gn` is embedding starlark-rust (0.14, from a fork) to let `BUILD`
files `load()` `.scl` modules and define rules. The `origin/starlark` branch
is the end-to-end version. Patterns worth copying:

1. **Split by dependency direction.** Pure model crates (`types`, `attr`,
   `rule`, `providers`, `depset`, `loader`) depend only on traits
   (`Session`, `EvalContext`, `Scope`, `TargetRef`); one `ffi` crate knows
   about C++. Everything else is tested with fakes (`testutils`:
   `FakeSession`, `FakeTarget`, an `Assert` wrapper over starlark's).
2. **Schema-driven kwargs.** Attribute schemas build a `ParametersSpec`, so
   required, unknown and duplicate keyword arguments are rejected by Starlark
   itself, and values are coerced into a typed Rust enum (`Attr`).
   Declaration-time checks (`mandatory` xor `default`, `allow_files` xor
   `allow_single_file`) are part of the schema.
3. **Freezing as validation.** A rule not assigned to a global fails to
   freeze; ephemeral context objects freeze to an error; only frozen values
   cross into C++. Plaster's "a scope call returns nothing modifiable" is the
   same mechanism.
4. **Phase-guarded contexts.** `require_bzl()`, `require_macro()` and
   `require_rule_impl()` read the phase from `Evaluator::extra`, so an API
   is only callable where it is meaningful. Plaster's equivalents are
   "plaster file", "library file" and "resolution".
5. **A memoising, thread-safe loader** with cycle detection and preloaded
   builtin modules (`//builtins:*.scl`).
6. **Host error mapping.** Starlark spans become GN `InputFile` locations,
   and each call-stack frame becomes a sub-error ("whence 'foo' was
   called"). Plaster needs the same, plus a second location in upstream.

And the costs to avoid:

- Forks of starlark-rust and `cxx`, made to expose `pub(crate)` items.
  Plaster's needs are simpler (no record types created from Rust) and should
  work with upstream starlark-rust.
- A checked-in generated `cxx` bridge, and a circular static-library link
  (the Rust tests link GN's C++ libraries).
- `&'static` lifetimes obtained by never freeing objects. Plaster's process
  is short-lived, so this is tolerable, but there is no need to design
  around it.

### Proposed layering

```
            .star files ──────────────┐
                                      ▼
  ┌──────────────── Rust ─────────────────────────────────────┐
  │ declare     dialect, globals, schemas, loader, freezing,  │
  │             phase-1 lints; a module per namespace         │
  │ graph       node keys, symbol graph, finalise, every      │
  │             invariant as a check                          │
  │ resolver    scopes bound to their matches, edits, and     │
  │             the statement and list actions                │
  │ lang/…      per-language backends: rules, bindings and    │
  │             their own actions                             │
  │ text        text scopes and regexes                       │
  │ shared      the shared actions, once scopes are bound     │
  │ edit        moves placed, checked edits applied           │
  │ ast_grep    the vendored ast-grep binary; scoped regexes  │
  └───────────────────────────────────────────────────────────┘
                 ▲ traits: Repository, Diagnostics
                 │ (crubit or cxx bridge)
  ┌──────────────── C++ (//base) ─────────────────────────────┐
  │ host CLI: git reads (pristine upstream), patch emission,  │
  │ .patchinfo, thread pool, error printing                   │
  └───────────────────────────────────────────────────────────┘
```

Notes:

- **Dependencies run one way.** Declarations depend on nothing; the graph
  on declarations; the resolver on the graph; each language's backend on
  the resolver; nothing on a backend but the pipeline. No shared ownership:
  each phase owns its output and hands it on, as a type of its own, so a
  later phase cannot be given an earlier one's output.
- **The vendored ast-grep binary,** not the crates: it already carries the
  custom GN grammar, is what the tree ships for every platform, and runs a
  file's matchers in one scan, replacing the subprocess per substitution
  that `run_ast_grep` spawns today.
- **C++ and `//base`** for the host: git plumbing, file I/O, patch
  generation and threading are already solved there, and building inside
  Chromium's GN puts the tool on the same toolchain as everything else.
  Chromium ships `cxx` in `third_party/rust` and Crubit support in the Rust
  toolchain; starlark-rust, `ast-grep-core` and their dependencies are not
  vendored and would have to be added through `gnrt`. Whether the host is
  C++ at all, or the whole tool is Rust with a thin launcher, is an open
  question below; the trait boundary makes it a late decision.
- **Incrementality.** Resolution is keyed on the hash of the file's
  declarations, the vocabulary version and the pristine upstream file; an
  upstream change to a file no plaster touches costs nothing.
- **Parallelism.** Phases 1 and 2 are per file and then global; phases 3 to
  5 are per upstream file, after one global step that records the values
  other files' checks need (ordinals of mirrored enums). Presubmit
  batching (`CheckPlasterFiles` splits into eight batches) becomes
  unnecessary.

## Vocabulary

Three layers, as in the first proposal, now complete.

- **Scopes** are specific to a language and name a syntactic construct.
  Their positional argument is the construct's name; keyword arguments
  disambiguate (`signature =`, `after =`, `where =`, `nth =`).
- **Actions** are shared. The same name means the same thing in every
  language, and each language decides which scopes accept it.
- **Specialised actions** exist only where the semantics are genuinely
  language-specific.

Scopes nest positionally (`scope("name", child, child, action = ...)`).
Actions are keyword arguments, or positional helper calls where an action
needs several arguments (`insert_after(anchor, code)`).
Starlark requires positional arguments before keyword arguments, so child
scopes always come first and the scope's own actions last.

### Shared actions

| Action | Accepted by | Meaning |
|---|---|---|
| `prepend = code` | bodies (function, method, target, block, element) | Insert at the start of the body |
| `append = code` | bodies | Insert at the end of the body |
| `before_return = code` | functions and methods (C++, Java, TypeScript, Python) | Insert before every `return` of the body, those of nested functions and lambdas aside; a `return` sharing its line, or held by an `if` or `else` without braces, is a conflict |
| `insert_before(anchor, code)` / `insert_after(anchor, code)` | within any scope, as children | Lines before or after the line holding `anchor`, a literal or an `re.pattern`, unique within the scope, at its indentation |
| `re.match(re.pattern(...), replace = ..., expect = 1)` | any scope | Scoped regex; the escape hatch (see "Matchers as Starlark configuration") |
| `remove = True` | declarations and code scopes in every language, list elements (object and dict keys, JSON5 entries), and text lines and regions; not `gn.target`, whose `remove` removes attributes | Delete the scope's lines, with the comments directly above them and a comment ending its last line; an element goes with its comma |
| `disable = True` | statements, calls, conditions, loops, switches, functions and methods | Keep the text but leave it out: `#if 0` in C++, line comments elsewhere |
| `wrap = guard` | C++ declarations and code; GN targets, templates and conditions | Surround with a guard: `preprocessor_if(...)`, `gn_if(...)` |
| `rename = name` | named declarations, C++ methods among them | Rename the declaration and every code token of its name in the file, members' names included, as a `chromium_src` `#define` does |
| `replace_token(old, new)` | within any scope, as children | Every code token `old`, as the file's grammar reads tokens, strings and comments aside; whole words in a file with no grammar |
| `add_entries = [...]` | enum-like scopes | Append entries, maintaining any sentinel |
| `append_element = x` / `remove_element = x` | list-like scopes | Add to or remove from a list, array, tuple, initialiser |
| `set = value` / `set = {key: value}` | value-bearing scopes | Replace a value or keyed values |
| `add_argument = text`, `argument_position = n` | call scopes | Add an argument at a call site: after the last, or at position `n`, from 0 |
| `add_parameter(text, position = "last", default = None)` | function scopes | Add a parameter, keeping declaration and definition consistent (parked with the symbol graph) |
| `add_and` / `add_or` / `set_condition` | condition-like scopes | Strengthen, weaken or replace a condition, parenthesising correctly |
| `add_import = ...` | file and import scopes | Language-appropriate import |

Tokens, calls' arguments and returns are found with ast-grep in the file's
grammar; text scopes, with the text.

### Shared helpers

| Helper | Purpose |
|---|---|
| `preprocessor_if(cond)`, `gn_if(cond)` | Guards for `wrap`; `jinja_if(cond)` with the XML vocabulary |
| `mirror(symbol, name)` | An entry that mirrors an exported symbol in another language |
| `re(pattern, flags = [])` | A regex anchor |
| `snippet("""...""")` | Code for any argument taking code, written in triple quotes on lines of their own at the plaster's indentation: it loses those lines and the indentation its lines share, and a blank line it opens or ends with sets it apart. A plain string is taken as written. |
| `gn.var(name)` | A GN identifier, as opposed to a string |

### C++ (`cxx`)

**Scopes**

| Scope | Matches | Disambiguation |
|---|---|---|
| `cxx.includes()` | the include preamble | – |
| `cxx.namespace(name)` | a namespace, `"a::b"` for a nested one; `""` is the anonymous namespace; types, functions and code nest in it | – |
| `cxx.type(name)` | class, struct or union | nested path `"Outer::Inner"` |
| `cxx.section(cxx.PUBLIC \| cxx.PROTECTED \| cxx.PRIVATE)` | an access section within a type; created if missing | `nth` |
| `cxx.method(name)` | a member declaration within a type | `signature =` its parameters' types, names and defaults aside; `expect = n` for all `n` overloads |
| `cxx.constructor()` / `cxx.destructor()` | declared within the enclosing type; out of line, `cxx.function("Foo::Foo")` | `nth =` |
| `cxx.field(name)` | a data member of the enclosing type | – |
| `cxx.function(name)` | a free function, or an out-of-line definition (`Class::Method`) | `signature =` its parameters' types, for overloads |
| `cxx.closure(var)` | the lambda a variable is initialised with (`lambda` is reserved) | – |
| `cxx.enum(name)` | a named enum; `cxx.enum(containing = "kX")` for an anonymous one, by an entry | – |
| `cxx.condition(expr)` | an `if`/`else if` by condition text, whitespace aside | `nth =` |
| `cxx.else_of(expr)` | the `else` branch of a condition, by the condition's text | `nth =` |
| `cxx.switch(expr)` | a switch, by what it switches on | `nth =` |
| `cxx.case(label)` | a case within a switch, by its label, or `"default"` | – |
| `cxx.loop(header)` | a `for`, range `for` or `while`, by what its parentheses hold, whitespace aside | `nth =` |
| `cxx.call(callee)` | a call within scope, by its callee as written (`"obj->Method"`, `"base::Bind"`) | `nth =`, `where_arg =` |
| `cxx.statement(text)` | a statement, by its text or the start of it, whitespace aside | `nth =` |
| `cxx.initialiser(var)` | the braced list a variable is initialised with, directly or as a call's argument (`base::MakeFixedFlatMap<...>({...})`) | – |
| `cxx.construction(type)` | the sites constructing `type`: `std::make_unique<T>` and its kin, and `new T` | `expect =` |
| `cxx.macro_list(name)` | an X-macro `#define` list (`CHROME_COMMON_ACTION_IDS`), read from the text | – |
| `cxx.feature(name)` | a `BASE_FEATURE` (and known wrapper macros), within a namespace or an `#if` branch | `expect =` |
| `cxx.pp_if(cond)` | an `#if`/`#elif` branch by condition, whitespace and continued lines aside, read from the text | `expect =`, `nth =` |
| `cxx.static_assert(containing)` | a `static_assert` whose condition contains the text | – |
| `cxx.metadata(class)` | a `BEGIN_METADATA ... END_METADATA` block, read from the text | – |

**Specialised actions**

| Action | On | Today |
|---|---|---|
| `make_virtual = True` | method, destructor | `make_virtual` (195 uses) |
| `drop_final = True` | type; method (`final` → `override`) | `drop_final` (6); 3 regexes for methods |
| `drop_const = True` | field, method | regex (no rewriter; `translate_bubble_view.h` notes the gap) |
| `friend = "class X"` / `friend_test = ("Suite", "Name")` or a list of pairs | type | `add_friend` (107); 6 `FRIEND_TEST_ALL_PREFIXES` regexes |
| `set_condition = cond`, `add_or`, `add_and` | `pp_if`: also the `#else` and `#endif` comments naming the condition | 21 regexes |
| `prepend`, `append` | `macro_list`: an entry a line; `metadata` (`append`): lines ahead of `END_METADATA` | 3 regexes |
| `prepend = code` / `append = code` | section: at its head, or at its end before the next section or the closing brace | `add_to_protected` (41), `add_to_public` (115); private: regex only |
| `add = [...]` | `includes()`: each header where clang-format sorts it | `add_include` (58) |
| `after = code` | `includes()`: after the leading directives, e.g. forward declarations | `add_after_includes` (18) |
| `add_entries = [...]`, `last = name` | enum: after its last entry, or before the sentinel `last`, re-pointed at the last new entry if it carries a value | `add_enum_entries` (10) |
| `wrap_body(then = code, result = "r")` | function | `after_function_impl` (57) |
| `rename_to_impl = name`, `wrapper = code` | function: renamed, with a function of its signature and `wrapper` as body in its place | 7 regexes |
| `replace = new`, `factory = function` | construction: another type, or a function in place of `std::make_unique<T>` | 48 `make_unique<X>`/`unique_ptr<X>`/`new X` regexes |
| `replace_callee`, `add_argument` | call | regex (`tab_icon.cc` notes the gap) |
| `insert_before`, `insert_after` | statement, condition, loop, call (its statement); field (as members) | ~170 regexes |
| `replace`, `remove = True` | statement | ~100 regexes |
| `add_or`, `add_and`, `prepend` | condition; `prepend` also on `else_of` and loop | 36 regexes |
| `append_element`, `remove_element`, `replace_element` | initialiser | 9 regexes |
| `wrap = "fmt({})"` | call: in place of its `{}` | 3 regexes (`GetCustomGraphicSize().value_or(\1)`) |
| `add_case = snippet(...)`: cases as code, or a list of them | switch: at its top, where no case falls into them; checked to be cases only, with labels the switch lacks, not ending in labels alone | 41 regexes |
| `add_entries`, `prepend`, `remove = True` | case | |
| `set_default = cxx.ENABLED_BY_DEFAULT \| cxx.DISABLED_BY_DEFAULT`, or per-platform code | feature | `set_feature_flag_default_state` (158) plus 14 regexes |
| `adjust = n` | static_assert: its integer, written `N + n` so upstream's stays visible | 13 regexes |
| `set_value = expr` | field: its default member initialiser | 21 regexes |
| `change_base = {old: new}` | type | regex |
| `add_capture = "&x"` | closure | 2 regexes (`tab_strip_model.cc`) |
| `move_to_end = True` | metadata: to the end of the file | 1 regex |
| `move_out = True` | function in a `cxx.namespace`: with the comments above it, to just after the namespace, taking the edits within it along | 1 regex (`url_pattern.cc`) |

**Examples**

```py
# base/test/launcher/test_launcher.h.star

# The chromium_src wrapper subclasses this as the Brave TestLauncher.
cxx.type("TestLauncher",
    cxx.method("OnTestFinished", make_virtual = True),
    cxx.method("MaybeSaveSummaryAsJSON", make_virtual = True),
    # OnTestFinished routes recorded results through this hook.
    cxx.section(cxx.PROTECTED,
        prepend = "virtual const TestResult& OnTestResult(const TestResult& result) = 0;"),
    rename = "TestLauncher_ChromiumImpl",
    friend = "class TestLauncher",
)
```

`rename` exports `TestLauncher_ChromiumImpl` and marks `TestLauncher` as
provided by Brave; the `.cc` plaster's out-of-line scopes are written against
upstream names and are renamed by the same symbol, not by a second
`rename_class` with `count: 0`.

```py
# components/sync/service/sync_prefs.cc.star

cxx.function(
    "SyncPrefs::GetPrefNameForType",
    # Brave's AI Chat type uses its own pref.
    cxx.switch("type", add_case = snippet("""
        case UserSelectableType::kAIChat:
          return prefs::internal::kSyncAIChat;
    """)),
)
```

Each `add_case` imports `cxx:UserSelectableType::kAIChat`; deleting the enum
plaster makes these fail in phase 2, not at link time on one platform.

```py
# chrome/browser/ui/tabs/tab_strip_model.cc.star
cxx.function("TabStripModel::DetermineNewSelectedIndex",
    cxx.closure("find_candidate", add_capture = "&extra_is_eligible"),
    # Brave restricts which tabs may be selected next (tree tabs).
    add_parameter = "base::FunctionRef<bool(int)> extra_is_eligible",
)
```

### Objective-C++ (`objc`, extends `cxx`)

All `cxx` scopes and actions apply to `.mm` files, plus:

| Scope / action | Matches | Today |
|---|---|---|
| `objc.interface(name)` / `objc.implementation(name)` | `@interface` / `@implementation` | regex |
| `objc.method("-setProgress:")` | a method by selector, with sign | regex (`dock_icon.mm`'s `count: 3`) |
| `objc.property(name)` | `@property` | regex |
| `replace_construction` | also `[X alloc]` | literal regex |
| `replace_token` | also property access (`obj.progress` → `_progress`) | literal regex |

`browser_prefs.mm`'s four "append to the end of `Register*Prefs`" regexes,
one of which spans 438 lines, become four `cxx.function(..., append = ...)`.

### Java (`java`)

Java has 139 regex entries and no rewriter at all, so it gains the most.

**Scopes**

| Scope | Matches | Disambiguation |
|---|---|---|
| `java.imports()` | the import block | – |
| `java.type(name)` | class, interface, record, enum or annotation type | nested in the scope of its enclosing type |
| `java.method(name)` | a method | `params = ["Context"]` for overloads |
| `java.constructor()` | a constructor | `params =` |
| `java.field(name)` | a field | – |
| `java.intdef(name)` | an `@IntDef` annotation together with its `@interface` constants | – |
| `java.enum(name)` | a Java enum | – |
| `java.anonymous(type)` | an anonymous class instantiating `type`, within a method, constructor or field | `args =` |
| `java.construction(type)` | the sites constructing `type`: `new Type(...)` and `Type::new` | `expect =` |
| `java.annotation(name)` | an annotation on the enclosing declaration, with `remove = True` (its line, if it has one to itself) or `replace = text` | – |
| `java.condition(expr)` | an `if`, by its condition, whitespace aside | – |
| `java.switch(expr)`, `java.case(label)` | a `switch` by what it switches on; a case by one of its labels, or `"default"` | – |
| `java.call(callee)` | a call, by its callee as written (`"setVisibility"` on any object, `"linkGroup.add"`) | `where_arg` |
| `java.statement(text)` | a statement, by its text or the start of it, whitespace aside | – |
| `java.initialiser(var)` | the array or `List.of(...)`-style call a variable or field is initialised with | – |
| `java.static_block()` | a static initialiser | – |

**Specialised actions**

| Action | On | Today (regex entries) |
|---|---|---|
| `visibility = java.PUBLIC \| java.PROTECTED \| java.PRIVATE \| java.PACKAGE` | type, method, field | ~20 |
| `drop_modifiers = ["final", ...]` / `add_modifiers = ["abstract"]` | type, method, field | ~5 |
| `extends = name` / `add_implements = name` | type | 2 |
| `replace = new` | construction, in any scope or the file; a qualified name needs no import | 24 (`new X(` → `new BraveX(`) |
| `add_entries = [...]` | intdef: constants take `NUM_ENTRIES`'s value onwards and it follows them, and the `@IntDef` list gains them; enum: constants after the last | 8 |
| `add` / `remove` | imports: each where google-java-format's AOSP order puts it, joining its group or as a new one | 13 |
| `prepend`, `append` | method, constructor (after its `super(...)` or `this(...)`): early returns among them, written as code; members of a type | 20 |
| `set_value = expr` | field | 2 |
| `rename_to_impl = name`, `wrapper = code`, `impl_visibility` | method: renamed, with a method of its signature and `wrapper` as body in its place | 3 (each re-emits the signature twice) |
| `insert_before`, `insert_after` | statement, condition, call (its statement); method, field (as members) | ~25 |
| `replace`, `remove = True` | statement | ~10 |
| `add_or`, `add_and` | condition, parenthesising where precedence needs it; and `prepend` into its branch | ~5 |
| `add_argument`, `replace_callee` | call | – |
| `add_case = snippet(...)`, `add_entries`, `prepend` | switch: cases as code at its top, in its own style (`case X:` or `case X ->`); case | – |
| `replace_element`, `remove_element` | initialiser | 7 |
| `add_annotation = "@Nullable"` / `remove_annotation` | declarations: on a line of its own, inline on a field | – |
| `append_element` | initialiser: after its last element, in its trailing comma style | 3 |

```py
# chrome/android/java/src/org/chromium/chrome/browser/contextmenu/ChromeContextMenuItem.java.star
java.type("ChromeContextMenuItem",
    # Brave's "Copy clean link" context menu item.
    java.intdef("Item", add_entries = ["COPY_CLEAN_LINK"]),
    java.initialiser("MENU_IDS", append_element = "R.id.contextmenu_copy_clean_link"),
)
```

Two DOTALL regexes, one of which captures the old count to renumber
`NUM_ENTRIES`, become one node whose two halves cannot disagree.

### TypeScript (`ts`)

**Scopes**

| Scope | Matches | Disambiguation |
|---|---|---|
| `ts.imports()` | the import block | – |
| `ts.type(name)` | a class (including custom element classes), at the top level, exported or not | – |
| `ts.method(name)` | a method of the enclosing class, a getter or static among them (`connectedCallback`, `static get properties`) | `nth =` for a getter and its setter |
| `ts.properties()` | the object a Polymer `static get properties()` or a Lit `static override get properties()` returns | – |
| `ts.interface(name)` | an interface | – |
| `ts.enum(name)` | an enum | – |
| `ts.variable(name)` | a `const`/`let`/`var` declaration within the enclosing scope, including array and object literals | – |
| `ts.function(name)` | a function declaration at the top level | – |
| `ts.object_key(key)` | a key, quoted or not, of an object literal within the enclosing scope | `nth =` |
| `ts.call(callee)` | call sites within the enclosing scope, e.g. `customElements.define` | `nth =`, `where_arg =` |
| `ts.statement(text)` | a statement within the enclosing scope, by its text or the start of it, whitespace aside | `nth =` |
| `ts.template(method = None)` | a Lit `html` template; its children are `html` scopes (see "Replacing the Lit mangler") | – |

**Actions**

| Action | On | Today |
|---|---|---|
| `add = [...]`: import statements in full, in order, joining the imports or set apart from code (and its doc comment) by a blank line | imports | `add_import` (9) |
| `add_named = {module: names}`: into the named imports from the module, or a statement of their own | imports | regex (`{html}` → `{html, nothing}`) |
| `add_members = [...]`, `after = name`: after the member named, or at the end | interface, class | 1 regex |
| `add_entries = [...]` (with `mirror`) | enum: after its last entry | 1 regex |
| `append_element`, `remove_element`, `replace_element` | variable: its array or object | 2 regexes |
| `add = {name: spec}` | properties: after the last | regex |
| `set = value`, `insert_after = [...]` | object key: its value; entries after it | 1 regex |
| `remove = True` on `ts.call("customElements.define", where_arg = "Class")`: the statement's line, keeping the blank line above | call | `drop_custom_element_registration` (9) |
| `add_argument`, `replace_callee`, `insert_before`, `insert_after` | call | |
| `insert_before`, `insert_after`, `replace`, `remove = True` | statement | 1 regex |
| `prepend`, `append` | method, function: early returns among them, written as code | 2 regexes |
| `insert_before`, `insert_after`: members around it, above its doc comment | method | 1 regex |

```py
# chrome/browser/resources/settings_shared/people_page/sync_browser_proxy.ts.star
# Brave's AI Chat sync type, alongside the upstream per-type flags.
ts.interface("SyncPrefs",
    add_members = [
        "aiChatManaged: boolean;",
        "aiChatRegistered: boolean;",
        "aiChatSynced: boolean;",
    ],
    after = "wifiConfigurationsSynced",
)
ts.variable("syncPrefsIndividualDataTypes", append_element = "'aiChatSynced'")
ts.enum("UserSelectableType",
    add_entries = [mirror("cxx:UserSelectableType::kAIChat", "AI_CHAT")])
```

### Python (`py`)

`DEPS`, `resource_ids.spec` and `.pyl` files are Python literals, and take
the same vocabulary.

**Scopes**

| Scope | Matches | Disambiguation |
|---|---|---|
| `py.imports()` | the import block | – |
| `py.type(name)` | a class, at the top level or in the enclosing class, decorated or not | – |
| `py.function(name)` | a function at the top level, decorated or not | – |
| `py.method(name)` | a method of the enclosing class | `nth =` for a property's getter and setter |
| `py.assignment(name)` | an assignment, augmented or annotated or not, by its target: at the top level, or within the enclosing scope | `where_element =`, `nth =` |
| `py.call(callee)` | call sites within the enclosing scope | `where_arg =`, `nth =` |
| `py.dict_key(key)` | a key, quoted or not, of a dict literal within the enclosing scope | `nth =` |
| `py.entry(name, key = "name")` | a dict literal in a list, by the value of its `key`: a `DEPS` hook | – |
| `py.condition(expr)` | an `if` within the enclosing scope | `nth =` |
| `py.main_guard()` | `if __name__ == '__main__':` | – |
| `py.statement(text)` | a statement within the enclosing scope, by its text or the start of it | `nth =` |

**Actions**

| Action | On | Today |
|---|---|---|
| `prepend_element`, `append_element`, `remove_element`, `replace_element` | assignment, dict key: its list, tuple, set or dict; `prepend_element` ahead of the comments opening it | 4 regexes (`dex.py`, `errorprone.py`, `proguard.py`, `resource_ids.spec`) |
| `set = value` | assignment, dict key | 3 regexes (`DEPS`, `css_to_wrapper.py`) |
| `insert_after = [...]`: entries after it, their later lines at its indent | dict key | 2 regexes (`resource_ids.spec`) |
| `add_argument`, `replace_callee`, `remove = True` | call | regex (`create_installer_archive.py`) |
| `insert_before`, `insert_after` | statement, assignment, call, condition (statements); function, method, class (definitions, set apart as PEP 8 sets them) | `add_before_line`, `add_after_line` |
| `prepend`, `append` | function, method (after its docstring), class, condition, main guard | regex |
| `add_or`, `add_and`, parenthesising a looser side | condition | – |
| `replace`, `remove = True` | statement | – |
| `add = [...]`: after the last top-level import | imports | – |
| `py.inline_chromium_src_override(file = None)` | file: before the last top-level `__main__` guard, or at the end | `inline_chromium_src_override` (40) |
| `add_decorator` | function, method, class: nearest its `def` | – |

```py
# DEPS.star
py.assignment("hooks",
    py.entry("mac_toolchain",
        # Brave downloads its own hermetic toolchain.
        py.dict_key("condition", set = "'False'"),
    ),
)
```

### GN (`gn`)

| Scope | Matches |
|---|---|
| `gn.imports()` | the file's imports |
| `gn.template(name)` | a `template()` |
| `gn.target(name, type = None)` | a target; the name may be an expression (`"target_name"`) |
| `gn.condition(expr)` | an `if` block by its condition, whitespace aside: directly in a target, created after the list's assignment if missing; or anywhere in a template, a condition or the file |
| `gn.variable(name)` | a file-scope assignment |

| Action | Today |
|---|---|
| `add = {list: value or [values]}`: after the list's assignment, or a new one; in written order | `add_literal_to_list` (238) |
| `extend = {list: value}`: at the end of the body, for a list defined elsewhere (`set_defaults`) | `add_literal_to_list` with `assume_defined` |
| `insert = {list: values}`: into the list literal where `gn format` sorts it (moving a `public_deps` value out of `deps`), or a new assignment at the style guide's position | `insert_into_list` (44), via `gn edit` today |
| `set = {attr: value}` / `remove = [attr]` | `set_attribute`, `remove_attribute`, via `gn edit` today |
| `append = code` (code, or a list of blocks, closing the body) | `append_to_target` (31) |
| `gn.imports(add = [...])`: above the first statement, joining any imports | `add_import` (18), `add_literal_to_list`'s `import` |
| `add` / `subtract` on `gn.variable`, `imported = True` for one an import supplies | `add_literal_to_variable` (15), `subtract_literal_from_variable` (0) |
| `retype = "component"`: the call declaring a target | 2 regexes (`source_set(` → `component(`) |
| `set_condition = expr` (in each of `expect` blocks), `add_and`, `add_or` on `gn.condition` | 8 regexes (`enable_desktop_android_extensions`) |

Every GN action resolves with ast-grep matchers over `tree-sitter-gn`. A query
on the imported Brave `.gni` checks that each `gn.var` exists there, which
replaces finding out at `gn gen`.

### Minor languages

| Language | Scopes | Actions |
|---|---|---|
| XML (`xml`) | `element(tag, where = {attr: value})`, `jinja_block(name)`, `region(after_comment, before_comment)` | `set_attribute`, `remove_attribute`, `rename_tag`, `append_child` (handles self-closing tags), `comment_out`, `wrap = jinja_if(...)` |
| JSON5 (`json5`) | `entry(name)`: the list entry with that `name`, as in Blink's `runtime_enabled_features`; `list(key)`: a list the top-level object holds | `set = {field: value}`; `prepend`/`append` elements; `set_runtime_feature_state` (22) |
| Proto (`proto`) | `imports()`, `message(name)`, `enum(name)` | `add_import`, `add_field` (checks the field number is unused), `add_entries` |
| IDL (`idl`) | `interface(name)`, `attribute(name)` | `add_extended_attribute`, `add_members` |
| Text (`text`) | `file()`, `line(text)` (whitespace aside), `region(start, end)`: from a line holding `start` to the next holding `end` | file: `prepend`, `append`; line: `insert_before`, `insert_after`, `replace`, `remove`; region: `prepend` after its first line, `append` before its last at the indentation within, `remove`; regexes and the shared children within any |

XML, JSON5, proto and IDL scopes resolve with ast-grep once their grammars
are added, and with regex matchers until then; the plaster files are the same
either way. `text` is for files with no grammar at all (`.tmpl`,
`.version`, `.txt`) and resolves only with regex matchers. Its `region` scope
still bounds them, which is the main improvement over a file-wide regex.

## Coverage

### Existing rewriters

Every one of today's 28 keys maps onto the vocabulary, most as a scope with a
generic action:

| Today | Becomes |
|---|---|
| `regex` | `regex(...)` inside the narrowest scope; file-wide only as a last resort |
| `add_after_line`, `add_before_line`, `add_at_end_of_the_file`, `add_after_copyright_notice` | `insert_after`/`insert_before` with a `text.line` anchor; `text.file(append = ...)` |
| `set_feature_flag_default_state` | `cxx.feature(name, set_default = ...)` |
| `make_virtual`, `drop_final`, `add_friend` | specialised actions on `cxx.type`/`cxx.method` |
| `preempt_function_impl` | `cxx.function(..., prepend = ...)`, its `return_if` written as the code it generates |
| `after_function_impl` | `cxx.function(..., wrap_body(...))` |
| `rename_class` | `cxx.type(..., rename = ...)` |
| `add_to_protected`, `add_to_public` | `cxx.section(cxx.PROTECTED, prepend = ...)`, `cxx.section(cxx.PUBLIC, append = ...)` |
| `add_enum_entries` | `cxx.enum(..., add_entries = ...)` |
| `add_include`, `add_after_includes` | `cxx.includes(add = ..., after = ...)` |
| `set_blink_runtime_enabled_feature_state` | `json5.entry(..., set_runtime_feature_state = ...)` |
| `add_literal_to_list`, `insert_into_list`, `set_attribute`, `remove_attribute`, `append_to_target`, `add_import` (gn), `add_literal_to_variable`, `subtract_literal_from_variable` | `gn.target`/`gn.variable` with `add`, `insert`, `set`, `unset`, `append`, `subtract` |
| `add_import` (ts), `drop_custom_element_registration` | `ts.imports`, `ts.call(..., remove = True)` |
| `inline_chromium_src_override` | `py.inline_chromium_src_override` |

The four `disambiguation` fields (`type`, `template`, `conditional`,
`class_name`) disappear into nesting. `count:` disappears except on scoped
`regex` and `replace_token`, where it is renamed `expect`.

### Gaps documented today

Each gap recorded in the tree is resolved by a scope argument rather than by
a new rewriter:

| Gap (location) | Resolution |
|---|---|
| `preempt_function_impl` cannot tell overloads apart (`allowlist.cc`, `tab_group_views.cc`; brave.dev/b/57607) | `cxx.function(name, signature = ...)` |
| `add_enum_entries` does not support anonymous enums (`chrome_descriptors_android.h`; brave-browser#57790) | `cxx.enum(containing = ...)` |
| No rewriter drops `const` from a member (`translate_bubble_view.h`) | `drop_const` |
| No rewriter drops a statement (`browser_tab_strip_controller.cc`) | `cxx.statement(..., remove = True)` or `disable = True` |
| No rewriter wraps a call result or argument (`dragging_tabs_session.cc`, `profile_menu_view.cc`) | `cxx.call(..., wrap_expression = ...)` |
| No rewriter replaces a callee (`tab_icon.cc`) | `cxx.call(..., replace_callee = ...)` |
| No single-call-site expression change (`permission_dashboard_controller.cc`) | `cxx.call(..., nth = ...)` with `replace` |
| A mid-function insertion that `preempt_function_impl` cannot express (`tab_strip_layout_helper.cc`) | `cxx.function(..., insert_after(...))` |
| `after_function_impl` fails with macros before the function | Scopes are always matched against a copy with export macros, conditionals, macros next to string literals and Views metadata macros blanked byte for byte, so the three `blank_*` flags are not plaster fields |
| `gn edit` refuses conditional attributes | `gn.condition(...)` scope, matched with ast-grep |
| No `private:` section rewriter (`url_request_http_job.h`, `html_canvas_element.h`) | `cxx.section(cxx.PRIVATE)` |

### Regex clusters

Clustering all 880 regex entries by intent (counts accurate to about ±10%):

| # | Intent | Entries | Languages | Becomes |
|---|---|---|---|---|
| 1 | Identifier or resource-id swap | 114 | cc 83, java 9, others 22 | `replace_token` in a scope |
| 2 | Insert a statement inside a body | 108 | cc 72, java 11, gn 9, others 16 | `insert_after`/`insert_before` in a function scope |
| 3 | Replace a statement or expression | 102 | cc 57, mm 16, h 11, java 10, others 8 | `replace` in a function scope; `replace_callee` |
| 4 | Swap an instantiated type | 79 | cc 48, java 24, mm 4, h 2 | `replace_construction` |
| 5 | Add a parameter or argument | 49 | cc 34, h 12, others 3 | `add_parameter`, `add_argument` (symbol-checked) |
| 6 | Function prologue or early return | 49 | cc 27, java 18, ts 3, gni 1 | `prepend` |
| 7 | Append to a list or initialiser | 44 | cc 17, h 8, others 19 | `append_element` |
| 8 | Rewrite a preprocessor or GN condition | 44 | cc 20, gn 15, others 9 | `pp_if`/`gn.condition` with `set_condition` |
| 9 | Add a switch case | 41 | cc 38, mm 2 | `add_case` (symbol-checked) |
| 10 | Change a literal or adjust a number | 34 | cc 15, h 8, spec 5, others 6 | `set_value`, `adjust` |
| 11 | Change modifiers | 27 | java 23, h 4 | `visibility`, `drop_modifiers`, `drop_final` |
| 12 | Add an `&&`/`\|\|` clause | 26 | cc 23, java 2, gn 1 | `and_condition`, `or_condition` |
| 13 | Add a class member or friend test | 23 | h 17, others 6 | section `prepend`/`append`, `friend_test` |
| 14 | Add enum entries (IntDef, TS, proto, kMaxValue) | 22 | h 11, java 8, others 3 | `add_entries`, `java.intdef` |
| 15 | Append at the end of a function | 22 | cc 11, mm 6, others 5 | `append`, `before_return` |
| 16 | Feature default | 19 | cc 14, others 5 | `set_default` |
| 17 | Disable or comment out | 19 | cc 12, xml 6, java 1 | `disable`, `comment_out` |
| 18 | Add or remove an import | 19 | java 13, others 6 | `add_import`, `remove_import` |
| 19 | XML attributes and elements | 18 | xml | `xml.*` |
| 20 | Rename to `_ChromiumImpl` | 10 | cc 7, java 3 | `rename_to_impl` |
| 21 | Force a constant | 8 | cc 5, java 2, h 1 | `replace` with a snippet or a literal |
| 22 | Wrap an expression | 3 | cc, java, mm | `wrap_expression` |

About 80 of these could migrate to an existing rewriter today (11 feature
defaults, 27 prologues, 8 enum extensions, 16 whole-line inserts, a handful
of includes, friends and GN edits); a further 127 `re_pattern:` entries are
literal and need only `pattern:`. A residue of roughly two dozen entries is
irreducible: edits inside regex or CSP string literals
(`java_cpp_features.py`, `read_anything_untrusted_ui.cc`), token families
with captures (`IDR_PRODUCT_LOGO_(\d+)_SHORTCUTS`), and multi-statement
semantic rewrites with no stable structure (`mojo_facade.mm`,
`importer_list.cc`, `keystone_install.sh`). These keep a regex, but a scoped
one.

## Replacing the Lit mangler

Brave changes Chromium's WebUI templates with the lit_mangler
(`tools/chromium_src/lit_mangler/`), not with plaster. A mangler is a
TypeScript file, `chromium_src/<path>/foo.html.ts.lit_mangler.ts` (or
`foo.html.lit_mangler.ts` for a raw `.html`), whose top-level `mangle()`
calls receive a jsdom `DocumentFragment` for one `html` template and edit it
with the DOM API. It runs at build time, inside Brave's override of
`preprocess_if_expr`, after `<if expr>` stripping; the TypeScript compiler
API locates the templates, jsdom parses and re-serialises the ones a mangler
edits. There are 44 manglers (27 in settings), with 72 `mangle()` calls,
and the plaster `.ts` rewrites already exist partly to serve them: "a
mangler can't add imports" (`security_page.html.ts.yaml`), so the imports
their insertions need are added by plaster.

The design in this document can make the mangler obsolete for templates.
It does not replace `injectStyle`, the `chromium_src` `.ts` overrides or
the `br/` modules, which add behaviour at runtime rather than edit source.

### Feasibility

ast-grep matches HTML inside Lit templates today. With the shipped
ast-grep (0.45.3), a `languageInjections` entry in `sgconfig.yml` injecting
`html` into TypeScript `template_string`s whose call is `html`:

- matched `<div id="name-and-version">` in the real upstream
  `extensions/item.html.ts`, with the element's span covering its whole
  subtree, `${...}` substitutions included;
- parsed every Lit binding form as an attribute (`?hidden="${...}"`,
  `@change=${...}`, `.pref=${...}`), quoted or not;
- parsed `<if expr="is_win">` blocks inside templates as elements, so they
  are scopes like any other.

One case breaks the HTML tokeniser: an unquoted binding containing `>`
(`@click=${() => this.go()}` ends the attribute at `=>`). Upstream has no
such binding in any `.html.ts` under `chrome/browser/resources`,
`components` or `ui/webui/resources`, but rather than rely on that, the
executor masks substitutions itself: it finds `template_substitution` nodes
with the TypeScript grammar, replaces each with inert text of the same
length, and runs the HTML matchers over the masked text, so offsets are
unchanged. This is the same technique as `CxxMacrosEraser`: an embedded
matcher, which the `ts.template` scope uses for its `html` children:

```py
sg.match(rule, language = "html", within = "m_template",
         mask = ["template_substitution"])
```

### What changes

| Mangler today | Plaster |
|---|---|
| Edits run at build time, in every WebUI `preprocess_if_expr` action, through a patched `preprocess_if_expr.py`/`.gni` and a Node process per mangled file | Edits are ordinary patches applied at sync; the build has no mangling step, and changing the engine does not invalidate every preprocess action |
| jsdom re-serialises each mangled template: attribute names are lowercased (`propertyCases` cache to recover `.camelCase`), unquoted `${}` attributes are force-quoted by regex, nested templates inside attribute values are dropped, `setAttribute` rejects `?`/`@` names so bindings are spliced through `outerHTML` | Span edits: upstream text outside an edit is never re-serialised, so every round-trip limitation in `docs/webui_overriding.md` disappears. `settings_ui.ts`'s runtime workaround for an un-round-trippable template can become a plaster |
| A missing template throws; a missing element is caught only by hand-written `throw new Error` (103 of them in 43 files); `mangleAll`, `?.` and `if (el)` skip silently (codehealth `lit-mangler-guards.md`) | Every scope must match exactly once and every edit must change something, by default; the opt-outs are named |
| Runs after `<if expr>` stripping, so per-platform elements may be absent (`a11y_page_index`'s deliberate `?.`), and 8 manglers are skipped by the snapshot test | Runs on pristine upstream, where `<if expr>` blocks are scopes: `html.if_expr("is_linux", html.element("#captions", remove = True))` |
| The snapshot test needs a built output directory and its own "Update Lit mangler snapshot." commits | The committed patch is the snapshot |
| Imports a mangled template needs come from a separate plaster file | One `.star` file holds the template edits and the imports, with the import checked as used |
| A template is selected by a text predicate (`t.text.includes('id="..."')`) | A template is a scope: `ts.template(method = "render")`, or the template containing a given element |
| `obsolete.py` and `dead-overrides.md` look for manglers whose target is gone | A plaster whose upstream file or scope is gone fails at sync |

### HTML vocabulary (`html`)

Shared by Lit templates (`ts.template(...)`), raw `.html` files and, where
it applies, XML:

| Mangler (DOM API) | Uses | `html` |
|---|---|---|
| `querySelector(sel)`, `getElementById(id)` | 94 | `html.element(selector)`: a CSS selector subset (tag, `#id`, `.class`, `[attr]`, `[attr="v"]`, descendant and child combinators), compiled to ast-grep rules (`inside`, `has`) |
| `closest(sel)` | 6 | nesting: the outer scope is the ancestor |
| `insertAdjacentHTML('beforebegin' \| 'afterbegin' \| 'beforeend' \| 'afterend', html)` | 36 | `insert_before`, `prepend`, `append`, `insert_after` |
| `.remove()` | 34 | `remove = True` |
| `setAttribute`, `removeAttribute` | 35 | `set_attribute = {"?hidden": "${...}"}`, `remove_attribute = [...]`; binding names are plain text |
| `classList.add/remove` | 6 | `add_class`, `remove_class` |
| `textContent = ''`, `innerHTML` | 24 | `set_content = ...`, `clear = True` |
| `replaceWith`, `outerHTML` | 14 | `replace = ...` |
| `mangleAll(fn, predicate)` | 7 | a scope with `expect = "1+"` |
| helpers such as `hideUnless(cond)` | – | library macros (`html.hide_unless(cond)` adds `?hidden="${!(cond)}"`) |

```py
# chrome/browser/resources/extensions/item.html.ts.star
ts.template(
    # Brave-hosted extensions are labelled next to their name.
    html.element("#name-and-version", insert_after = """
<div ?hidden="${!this.isBraveHosted_(this.data.id)}" class="brave-hosted">
  $i18n{braveHosted}
</div>
"""),
    method = "render",
)
```

Compared with today's mangler for the same edit, the binding needs no
escaping (`\${...}` inside a JavaScript template literal) and there is no
`throw` to remember. Where an insertion needs an import, as
`history/app.html.ts` needs `loadTimeData` today, the `ts.imports(...)`
declaration sits in the same file instead of a separate plaster.

### Migration

Manglers migrate one at a time. The mangler snapshot (the diff of mangled
output against upstream) is the oracle: the plaster's patch must equal it,
except where jsdom altered text it did not mean to change (lowercased
names, forced quotes). Those differences are improvements, reviewed once per
file. When the last mangler is gone, the build hook in `preprocess_if_expr`,
its `.gni` inputs, `touchOverriddenFiles`'s mangler mapping, the snapshot
test and the codehealth rules about manglers are deleted. Polymer template
modifications (`RegisterPolymerTemplateModifications`, five files) are
candidates for the same treatment, since Polymer templates are HTML too; the
other Polymer runtime overrides are out of scope.

## Sharing a runtime with infra configuration

Three Python configuration surfaces already behave like Starlark by
convention, and each shows a gap that the runtime closes by construction.

| Surface | Declares | Enforces today | Gap the runtime closes |
|---|---|---|---|
| `great_infra/cq` | config groups, services, try jobs, GitHub/Gerrit hosts | frozen dataclasses; an AST purity lint (`gerrit/snapshot.py:118-164`); `validate()` collects all errors; modules evaluated in isolation | The purity lint becomes the dialect; isolation becomes `exec`; locations come from the interpreter rather than reconstructed |
| `great_infra/gerrit` | projects, groups, service accounts, labels, access | duplicate names at declaration; `validate()` for unknown references, ancestry cycles, label ranges | A single global mutable `Registry` shared by all modules becomes a frozen graph; cross-file string references become checked edges |
| `brave/infra/config` | GN arg configs, builder specs, targets, bundles, builders | per-registry uniqueness; eager bundle expansion; `check_builder_spec` at render | Load order matters (targets before builders); `builders.defaults` leaks across modules; unreached GN configs are never validated; `Builder`/`Bundle` are mutable. Scoped `var`s, explicit `exec` order and a finalise step that visits every node close each one |

The node, key, edge, finalise and error-with-trace machinery is the same for
all four tools. A shared Rust crate (`brave_starlark`: dialect presets,
loader, graph, diagnostics, test harness) with domain crates on top
(`plaster`, `cq`, `gerrit`, `builders`) amortises the vendoring of
starlark-rust and the FFI boundary over all of them, and means that every
configuration in the organisation is formatted by buildifier and read in the
same idiom.

Plaster is the hardest of the four, because only it resolves against an
external tree; the other three go straight from finalise to generators. Starting the shared crate with `cq` (the smallest, and already
written to "keep to what Starlark allows") would prove the graph and
diagnostics layers before plaster depends on them.

## Migration

1. **Retire `gn edit`.** Re-express `insert_into_list`, `set_attribute` and
   `remove_attribute` as ast-grep ops in `rewriters.pyl`. This may change
   patches (49 entries); those diffs are reviewed once.
2. **Evaluator and engine.** Land the Rust engine, and a converter from
   today's YAML to `.star` for the vocabulary it covers. Replaying the
   converted plasters against the tree, every patch must be byte-identical
   to the committed one; the count of identical patches per rewriter tracks
   progress. YAML becomes deprecated: both front ends accept input, a switch
   disables YAML, and the YAML path is deleted once the tree has no YAML
   left.
3. **Vocabulary in usage order.** Add vocabulary in the order the tree uses
   it, each item done when its real patches reproduce.
4. **Narrow the regexes.** Move each regex into the narrowest scope that
   contains it; then replace the clusters above with structured actions.
   This step is incremental and can be done per directory.
5. **Turn on cross-file invariants.** Symbol checks start as warnings, then
   become errors once the tree is clean.

Step 2 changes no patch. Step 4 changes patches only in whitespace that YAML
plasters capture and replay by hand; those changes are reviewed once.

## Open questions

1. **Host language.** C++ with `//base` puts the tool on Chromium's
   toolchain and reuses its git and file plumbing; an all-Rust tool avoids a
   bridge entirely, since evaluation, the graph and resolution are all
   Rust.
2. **starlark-rust in Chromium.** Vendoring it through `gnrt` adds about a
   dozen crates. Should it live in `brave/third_party/rust`, and is the GN
   fork's reason (constructing records from Rust) avoidable for plaster?
3. **Symbol identity.** Dual short and qualified symbol nodes (above) make
   the common case checkable in phase 2. The qualified name of an upstream
   symbol is only known after matching, in phase 3; should finalisation
   require plaster files to spell qualified names where a short one is
   ambiguous, or should resolution settle the ambiguity from upstream
   namespaces?
4. **Edges into Brave sources.** `friend("class TestLauncher")` and
   `replace_construction("TabGroupsPane", "BraveTabGroupsPane")` depend on
   classes in `chromium_src` and Brave's Java tree. Should phase 4 also query
   Brave sources to check them, or is compilation enough?
5. **Rationale.** A lint requiring a comment above each top-level
   declaration, or a `why =` attribute surfaced in error messages? This
   proposal prefers the lint.
6. **Per-platform feature defaults.** `set_default` cannot inject `#if`
   today, and per-platform defaults use a plain regex. Should `set_default`
   accept `per_platform({...})`, and which form should it emit?
7. **Library macros.** How much compound vocabulary belongs in library
   `.star` macros rather than in the engine? A `sync_data_type()` rule is
   compelling; a rule per Brave feature is not.
8. **Grammars.** Which custom grammars are worth adding, and in what order?
   XML (9 files, 24 regexes) and JSON5 are the obvious candidates; proto and
   IDL have too few plasters to pay for themselves yet.
9. **Objective-C++ and embedded languages.** `.mm` files parse as C++, so
   Objective-C constructs stay regex-only. There is no maintained
   Objective-C++ grammar; is a regex vocabulary for `objc.*` enough, or
   should one be written? (For Lit templates the equivalent question is
   answered: ast-grep's language injection reaches them; see "Replacing the
   Lit mangler".)
