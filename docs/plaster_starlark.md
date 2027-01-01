# 🩹 _Plaster_ in Starlark

Starlark _plasters_ express Brave's changes to upstream sources as targeted
edits to the syntax tree, rather than as regex substitutions. A plaster file is
a `.star` file under `rewrite/`. It names the construct to change, such as a
function, a class, a switch, a GN target or a Java method, and what to do to it.
The engine finds the construct in upstream, makes the edit, and writes the
patch.

This page covers writing and applying Starlark plasters. For the YAML plasters
in `rewrite/`, see [Patching with `plaster`](plaster.md).

> [!NOTE]
>
> Starlark plasters are applied with `tools/plaster/run_plaster.py`.
> `tools/cr/plaster.py` does not yet find `.star` files.

## Why Starlark

- **Edits follow the code, not its text.** A plaster that adds a case to the
  `type` switch in `GetPrefNameForType` keeps working when upstream reformats
  the function, renames a variable, or reorders its cases.
- **Failures are specific.** Every plaster states what it expects to find. If a
  rebase moves or removes it, the failure names the call that no longer matches,
  and the line in the plaster.
- **Each edit is described.** A call that changes code carries a comment that
  says what it does and why, so reviewers read intent, not a diff.
- **The vocabulary is typed.** Scopes and values are checked when the file is
  evaluated: a typo or an option that does not apply to a scope fails before
  upstream is read.
- **The patch is unchanged.** The result is the same `patches/*.patch` and
  `.patchinfo` that YAML plasters produce.

Regexes remain available, scoped to the construct they belong to, for what the
vocabulary does not cover.

## How does it work

A plaster file is evaluated into a tree of _scopes_. Each scope selects a
construct in the upstream file and holds the actions to apply to it. Scopes
nest, and a nested scope matches only within its parent.

```python
cxx.namespace(
    "syncer",
    cxx.function(
        "SyncPrefs::GetPrefNameForType",
        # Return the kSyncAIChat pref for the kAIChat type.
        cxx.switch("type", add_case = snippet("""
            case UserSelectableType::kAIChat:
              return prefs::internal::kSyncAIChat;
        """)),
    ),
)
```

Applying a plaster runs these phases:

1. **Evaluate** the `.star` file. It declares scopes and actions, and runs no
   other code.
2. **Build the graph** of every declaration, and check its structure: one
   plaster per source, valid nesting, only the vocabulary of the source's
   language, and a description on every call that edits.
3. **Resolve** the scopes against pristine upstream, the source as `HEAD` holds
   it, using ast-grep, and record the edits each action makes.
4. **Check** the result. Every scope must match as often as it says, edits must
   lie within their scope, not overlap, and change something.
5. **Write** the edited source, the patch and the `.patchinfo`.

All problems found in a phase are reported together.

## Files

A plaster is named for the source it patches, with `.star` after the source's
name. The path below `rewrite/` is the source's path relative to Chromium's
`src/`.

| What           | Path                                                                  |
| -------------- | --------------------------------------------------------------------- |
| Plaster file   | `brave/rewrite/components/sync/base/user_selectable_type.h.star`      |
| Source file    | `components/sync/base/user_selectable_type.h`                         |
| Patch file     | `brave/patches/components-sync-base-user_selectable_type.h.patch`     |
| Patchinfo file | `brave/patches/components-sync-base-user_selectable_type.h.patchinfo` |

A source has one plaster file: do not keep a `.yaml` and a `.star` plaster for
the same source. Repositories other than Chromium's `src` are supported if they
are listed in `patches/.repositories.cfg`, under their own directory in
`rewrite/` and `patches/`.

The source's language comes from its name: `.h`, `.cc`, `.mm` and `.cpp` are
C++, `.java` is Java, `.ts` is TypeScript, `.py` is Python, `.gn` and `.gni` are
GN, and `.json5` is JSON5. Any other file can be edited with `text.` scopes and
regexes.

## Creating a plaster

Suppose Brave adds a type to the `UserSelectableType` enum in
`components/sync/base/user_selectable_type.h`. Create
`rewrite/components/sync/base/user_selectable_type.h.star`:

```python
# Brave's AI Chat type, before the count.
cxx.enum("UserSelectableType", add_entries = ["kAIChat"], last = "kLastType")
```

On this upstream code:

```cpp
enum class UserSelectableType {
  kBookmarks,
  kPreferences,
  kLastType = kPreferences
};
```

the plaster makes this change:

```diff
 enum class UserSelectableType {
   kBookmarks,
   kPreferences,
-  kLastType = kPreferences
+  kAIChat,
+  kLastType = kAIChat
 };
```

Try a plaster on a copy of upstream before applying it:

```sh
brave/tools/plaster/run_plaster.py try plaster.star upstream.h
```

`try` prints the diff the plaster makes, in the language of the file given.

### Descriptions

Every call that changes code must have a comment directly above it, without a
blank line between, saying what it does and why. A call that only holds other
scopes needs none.

```python
# Brave's subclass reuses the name and reaches its privates.
cxx.type(
    "TestLauncher",
    # The subclass overrides it.
    cxx.method("OnTestFinished", add = cxx.VIRTUAL),
    rename = "TestLauncher_ChromiumImpl",
    friend = "class BraveTestLauncher",
)
```

Here both the type, which is renamed and befriended, and the method, which is
made virtual, are described. Building the graph fails for a call that edits and
has no description. Write the reason, not a restatement of the call: _"Brave's
subclass overrides it"_, not _"makes it virtual"_.

### Scopes

A scope is a call such as `cxx.function("Name", ...)`. Its first argument names
the construct. Its other positional arguments are the scopes and verbs nested in
it, and its keyword arguments are the actions it applies.

```python
# Brave's subclass takes the class's name.
cxx.type(
    "Foo",
    # Brave overrides it.
    cxx.method("Bar", add = cxx.VIRTUAL),
    # Brave has its own.
    cxx.method("Baz", remove()),
    rename = "Foo_ChromiumImpl",
)
```

Here `"Foo"` names the construct, `cxx.method(...)` is a nested scope,
`remove()` is a verb, and `rename` is an action.

Each scope must match exactly once within its parent, or in the whole file at
the top level. A scope that matches nothing, or twice, is an error that names
it. Three keywords adjust that, where a scope offers them:

| Keyword     | Meaning                                                                   |
| ----------- | ------------------------------------------------------------------------- |
| `expect`    | How many times the scope matches: a number, or `"1+"` for at least one    |
| `nth`       | Which of several matches to use, counting from 1                          |
| `signature` | The parameter types of the overload to use, for C++ functions and methods |

Calls and similar scopes take `where_arg` to tell calls of one callee apart by
an argument they hold.

### Vocabulary

Each language has its own scopes, listed below. Run
`tools/plaster/run_plaster.py help NAMESPACE` to list a namespace, and
`help NAME` to see one in full, with its arguments and examples.

| Namespace | Scopes                                                                                                                                                                                                                                                                                                                    |
| --------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `cxx`     | `namespace`, `type`, `struct`, `union`, `section`, `method`, `field`, `constructor`, `destructor`, `function`, `enum`, `feature`, `includes`, `switch`, `case`, `call`, `statement`, `condition`, `else_of`, `loop`, `construction`, `initialiser`, `closure`, `pp_if`, `macro_list`, `metadata`, `static_assert`, `name` |
| `java`    | `type`, `method`, `constructor`, `field`, `enum`, `intdef`, `anonymous`, `static_block`, `switch`, `case`, `call`, `statement`, `condition`, `construction`, `initialiser`, `annotation`, `imports`                                                                                                                       |
| `ts`      | `type`, `interface`, `enum`, `function`, `method`, `properties`, `variable`, `object_key`, `call`, `statement`, `imports`                                                                                                                                                                                                 |
| `py`      | `type`, `function`, `method`, `assignment`, `call`, `condition`, `dict_key`, `entry`, `statement`, `main_guard`, `imports`, `inline_chromium_src_override`                                                                                                                                                                |
| `gn`      | `target`, `template`, `condition`, `variable`, `imports`                                                                                                                                                                                                                                                                  |
| `json5`   | `list`, `entry`                                                                                                                                                                                                                                                                                                           |
| `text`    | `file`, `line`, `region`                                                                                                                                                                                                                                                                                                  |
| `re`      | `match`, `pattern`, `literal`                                                                                                                                                                                                                                                                                             |

The generated [reference](../tools/plaster/docs/reference.md) documents every
one, with examples that the engine's tests build and apply.

### Actions shared by every language

These apply to scopes in any language, where the scope takes them:

| Action                          | Effect                                                                   |
| ------------------------------- | ------------------------------------------------------------------------ |
| `remove()`                      | Removes the scope's lines, with the comments directly above them         |
| `disable()`                     | Keeps the lines but out of the build: `#if 0` in C++, comments elsewhere |
| `wrap = preprocessor_if("...")` | Surrounds the scope with `#if` and `#endif` (C++)                        |
| `wrap = gn_if("...")`           | Surrounds the scope with a GN `if` block                                 |
| `rename = "Name"`               | Renames the declaration and every code token of its name in the file     |
| `before_return = code`          | Inserts code before each `return` of the body, those of lambdas aside    |
| `replace_token("old", "new")`   | Replaces each code token `old` within the enclosing scope                |
| `insert_before("anchor", code)` | Inserts code on lines before the line holding `anchor`                   |
| `insert_after("anchor", code)`  | Inserts code on lines after the line holding `anchor`                    |

`remove()` and `disable()` are _verbs_. They are written among a scope's nested
scopes, take no value, and a scope that does not take one rejects it. A scope
removed takes nothing else.

### Code

Where an argument is code placed on lines of its own, a plain string is taken as
written. Write multi-line code with `snippet`:

```python
cxx.function(
    "SyncPrefs::GetPrefNameForType",
    # Return the kSyncAIChat pref for the kAIChat type.
    cxx.switch("type", add_case = snippet("""
        case UserSelectableType::kAIChat:
          return prefs::internal::kSyncAIChat;
    """)),
)
```

`snippet` removes the line break the block opens with, its closing line of
blanks, and the indentation its lines share, so the block reads as the code it
inserts and takes the indentation of the place it goes. A blank line at its
start or end sets the code apart from its neighbours.

### Constants

Where an argument takes one of a fixed set of values, it takes a constant of its
own type, and any other value is an error at the call.

| Type                 | Constants                                                                                                        | Used by                                  |
| -------------------- | ---------------------------------------------------------------------------------------------------------------- | ---------------------------------------- |
| `cxx.Access`         | `cxx.PUBLIC`, `cxx.PROTECTED`, `cxx.PRIVATE`                                                                     | `cxx.section(access)`                    |
| `cxx.Modifier`       | `cxx.VIRTUAL`, `cxx.FINAL`, `cxx.CONST`                                                                          | `add` and `drop` of C++ scopes           |
| `cxx.Destination`    | `cxx.AFTER_NAMESPACE`, `cxx.END_OF_FILE`                                                                         | `move`                                   |
| `cxx.FeatureDefault` | `cxx.ENABLED_BY_DEFAULT`, `cxx.DISABLED_BY_DEFAULT`                                                              | `cxx.feature(set_default)`               |
| `cxx.Anonymous`      | `cxx.ANONYMOUS`                                                                                                  | `cxx.namespace(name)`, the anonymous one |
| `java.Visibility`    | `java.PUBLIC`, `java.PROTECTED`, `java.PRIVATE`, `java.PACKAGE`                                                  | `visibility`, `impl_visibility`          |
| `java.Modifier`      | `java.ABSTRACT`, `java.STATIC`, `java.FINAL`, `java.TRANSIENT`, `java.VOLATILE`, `java.SYNCHRONIZED`, and others | `add` and `drop` of Java scopes          |
| `json5.RuntimeState` | `json5.ENABLED`, `json5.DISABLED`                                                                                | `json5.entry(set_runtime_feature_state)` |

`add` and `drop` take one constant or a list: `drop = cxx.FINAL`,
`add = [java.ABSTRACT, java.STATIC]`.

### Regexes

A regex is the fallback for what no scope covers. It searches only the text of
the scope it is in, or the whole file at the top level, and its matches are
checked against `expect` like any scope's.

```python
cxx.function(
    "GetTopLevelRoute",
    # Brave's top level route is GET_STARTED.
    re.match(re.literal("routes.PEOPLE;"), replace = "routes.GET_STARTED;"),
)
```

`re.literal(text)` matches text exactly. `re.pattern(regex)` takes the syntax of
Rust's `regex` crate, with `$name` and `${1}` in replacements; pass
`fancy = True` for lookaround and backreferences. A regex that has a scope for
it is better written as the scope: prefer `cxx.statement(..., remove())` to a
regex that deletes the same line.

## Applying a plaster

Apply plasters with `tools/plaster/run_plaster.py`, which builds the engine on
first use, under `out/plaster`, with Chromium's Rust toolchain, and then runs
it. The first build needs network access and takes about a minute. The commands
in this page run from `src/brave`.

```sh
tools/plaster/run_plaster.py apply rewrite/components/sync/base/user_selectable_type.h.star
tools/plaster/run_plaster.py apply --check rewrite/components/sync/base/user_selectable_type.h.star
tools/plaster/run_plaster.py apply --all
```

`apply` writes the edited source in the source's repository, the patch under
`patches/`, and the `.patchinfo` that records the checksums of all three, each
only when its content changes. It applies the plasters named, or every `.star`
plaster with `--all`, and nothing when given neither.

`--check` writes nothing. It exits with 2 if a plaster's source or patch would
change, and with 1 if a plaster fails.

Other commands:

| Command                      | Does                                                      |
| ---------------------------- | --------------------------------------------------------- |
| `help [NAMESPACE or NAME]`   | Documents the vocabulary, with examples                   |
| `try PLASTER UPSTREAM`       | Prints the diff a plaster makes to a copy of upstream     |
| `patch rewrite .. [FILE...]` | Prints the patch for each plastered file, writing nothing |
| `explain rewrite FILE`       | Prints the ast-grep rules resolving a file runs           |

## Converting a YAML plaster

`convert` writes a `.star` plaster for each YAML plaster it has vocabulary for,
and `replay` applies each YAML plaster's conversion to pristine upstream and
compares its patch with the committed one:

```sh
tools/plaster/run_plaster.py convert rewrite /tmp/converted
tools/plaster/run_plaster.py replay rewrite .. /tmp/replay.tsv
```

`replay` prints, per rewriter, how many plasters come out identical, differ only
in whitespace, differ, are stale (the committed patch is against an older
upstream), or failed. A conversion is ready to land when its patch is identical.
Converted files are formatted with `lucicfg fmt`, which must be on `PATH`.

## Errors

Errors name the call responsible, as `file:line:column`, and say what to do.

| Message                                              | Meaning and fix                                                                   |
| ---------------------------------------------------- | --------------------------------------------------------------------------------- |
| `... matches nothing in ...`                         | Upstream no longer holds the construct. Update the plaster to follow it.          |
| `... matches 2 times in ...`                         | The scope is ambiguous. Nest it in a narrower scope, or add `nth` or `signature`. |
| `... has no description`                             | Add a comment directly above the call.                                            |
| `... cannot be declared in ...`                      | The scope cannot nest there. See the scope's page in `help`.                      |
| `... cannot be declared for ...`                     | The scope belongs to another language than the source.                            |
| `... is already included`, `... is already imported` | Upstream already has what the plaster adds. Remove the plaster, or the action.    |
| `replacing ... with itself changes nothing`          | An edit that changes nothing is an error. Remove it.                              |
| `edits overlap`                                      | Two actions edit the same text. Combine them, or scope one narrower.              |
| `Type of parameter ... doesn't match`                | A constant of the wrong type, or a string where a constant is required.           |
| ``... takes no `remove()` ``                         | The scope has no verb of that name. See its page in `help`.                       |

## Best practices

- **Prefer a scope over a regex.** A scope follows the construct; a regex
  follows the text.
- **Nest scopes to narrow them.** A function inside a namespace is found by its
  name there, not by its text anywhere.
- **Name the cause in descriptions.** Say why Brave needs the change. The
  mechanics are in the call.
- **One plaster per source.** Put all of a file's changes in it, in the order
  the source reads.
- **Use constants and verbs.** `drop = cxx.FINAL` and `remove()` fail at the
  call when misused; strings and flags do not.
- **Use `snippet` for code of several lines.** It keeps the plaster's
  indentation out of the code.
- **Run `try` on a copy of upstream before applying**, and `apply --check`
  before committing.
- **Format with `pnpm run format`.** It formats `.star` files with
  `lucicfg fmt`.
