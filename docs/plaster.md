# 🩹 _Plaster_ and semantical patching

_Plaster_ is an experimental tool being introduced in Brave to allow us to apply
changes to upstream sources files, by relying on regex transformations to search
for patterns and apply substitutions.

> [!IMPORTANT]
>
> Before writing or modifying a plaster file, read
> [Plaster Dos and Don'ts](plaster_dos_and_donts.md). It collects the rules and
> examples that keep plasters robust across Chromium rebases, and is required
> reading for anyone touching `rewrite/`.

## Why 🩹 _Plaster_

The two traditional approaches to introduce changes to Chromium have been `git`
patches (i.e. `patches/`), and language overrides (i.e. `chromium_src/`). The
use of patches is in general avoided whenever possible, as they tend to easily
run into conflicts when rebasing Brave onto a newer Chromium version. With
language overrides, although more flexible than patches, they tend to be
invisible in the source code target, hard to interpret, and lead to many cases
of unintended replacements.

Using regexes, _Plaster_ avoids the brittleness of patch files, while providing
matching mechanisms that are more flexible than the methods currently employed
for macro replacement. This also means a language-agnostic way to approach
source changes semantically. _Plaster_ changes can be both seen in place, as
well as audited as patch files.

## How does it work

_Plaster_ files are placed under `rewrite/`, using a `.yaml` extension, and they
are supposed to match the path for the file being plastered.

> [!NOTE]
>
> Repositories other than Chromium's `src` are supported if they are listed in
> `patches/.repositories.cfg`.

Each plaster file will be used to apply changes into a given source, and then
generate a patch for the effected changes.

For example, imagine you want to append Brave-specific entries to the upstream
`RequestType` enum in `components/permissions/request_type.h`. You would care
about the following files.

- **Plaster file:** `brave/rewrite/components/permissions/request_type.h.yaml`
- **Source file:** `components/permissions/request_type.h`
- **Patch file:** `brave/patches/components-permissions-request_type.h.patch`

### Creating a plaster file

A plaster file is a YAML file that lists substitutions to be applied to the
corresponding source, based on its path. The following plaster appends
Brave-specific values to the upstream `RequestType` enum.

Creating the source file with `vscode`:

```sh
code rewrite/components/permissions/request_type.h.yaml
```

We can use a regex that anchors on the enum's outer braces and on the existing
`kMaxValue = <something>` line, and then inserts the Brave entries plus a new
`kMaxValue` just before the closing `}`:

```yaml
# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

substitutions:
  - description: |
      Append Brave-specific entries to `RequestType`

      This plaster is generic enough to guarantee that our entries are always last,
      and that they also become the new kMaxValue.
    regex:
      re_pattern: '(enum class RequestType \{.+?,)(\s+)kMaxValue = \w+'
      re_flags: [DOTALL]
      replace: |-
        \1
          kWidevine,
          kBraveEthereum,
          kBraveSolana,
          kBraveOpenAIChat,
          kBraveGoogleSignInPermission,
          kBraveCardano,
          kBraveMinValue = kWidevine,
          kBraveMaxValue = kBraveCardano,
          kMaxValue = kBraveCardano
```

_Plaster_ substitutions are listed under `substitutions:`. _Plaster_ loads the
contents of a source from `git`, as the source of truth, not from whatever is on
disk, and then it applies each substitution cumulatively to the contents of the
target source, updating the upstream source at the end.

Each item under `substitutions:` carries a rewrite (grouped under a key naming
its type, e.g. `regex:`) plus an optional `count` that enforces the number of
rewrites the item is expected to make.

> [!NOTE]
>
> The default value for `count` is `1` so `count=1` can be omitted, whilst
> `count=0` mean "at least one or more matches".

The default rewrite is a **regex** substitution, whose fields are grouped under
a `regex:` key (as in the example above):

```yaml
substitutions:
  - description: ''
    count: 1 # 1 is the default; 0 means "one or more matches".
    regex:
      # One of either pattern or re_pattern must be specified.
      pattern: '' # non-regex pattern (string will be escaped)
      re_pattern: '' # regex pattern
      replace: ''
      re_flags: [] # traditional Python `re` flag names, e.g. [DOTALL]
```

Use YAML's `|` / `|-` block scalars when you need multi-line `replace` or
`description` values — `|` keeps a trailing newline, `|-` strips it.
Single-quoted YAML strings preserve backslashes literally, which is useful for
regex patterns (`'\s'` stays as the two characters `\s`, not interpreted by
YAML).

### Rewriters

The keyed rewrite (`regex:` above) is a **rewriter**. There is on-going work to
introduce more rewriters. These are the ones we have supported for now.

| Rewriter                                  | Namespace | Kind  | Description                                           |
| ----------------------------------------- | --------- | ----- | ----------------------------------------------------- |
| `regex`                                   | `all`     | text  | A Python `re.subn` substitution (the default).        |
| `add_after_line`                          | `all`     | macro | Inserts code after a given line.                      |
| `add_before_line`                         | `all`     | macro | Inserts code before a given line.                     |
| `add_after_copyright_notice`              | `all`     | macro | Inserts code after the copyright notice.              |
| `add_at_end_of_the_file`                  | `all`     | macro | Appends code at the end of a file.                    |
| `make_virtual`                            | `cxx`     | AST   | Prepends `virtual ` to a C++ method declaration.      |
| `add_friend`                              | `cxx`     | AST   | Adds a `friend` declaration to a private section.     |
| `drop_final`                              | `cxx`     | AST   | Removes `final` from a C++ class declaration.         |
| `preempt_function_impl`                   | `cxx`     | AST   | Inserts at the top of a C++ function body.            |
| `after_function_impl`                     | `cxx`     | AST   | Wraps a C++ function body and runs code after.        |
| `rename_class`                            | `cxx`     | AST   | Renames a C++ class.                                  |
| `add_to_protected`                        | `cxx`     | AST   | Adds a member to a class `protected:` section.        |
| `add_to_public`                           | `cxx`     | AST   | Appends a member to a class `public:` section.        |
| `add_enum_entries`                        | `cxx`     | AST   | Appends entries to the end of a C++ enum.             |
| `add_include`                             | `cxx`     | AST   | Adds `#include`(s), in order.                         |
| `add_after_includes`                      | `cxx`     | AST   | Inserts code after the includes, e.g. forward decls.  |
| `set_feature_flag_default_state`          | `cxx`     | macro | Sets a `BASE_FEATURE`'s default state.                |
| `insert_into_list`                        | `gn`      | gn    | Inserts value(s) into a target's list attribute.      |
| `set_attribute`                           | `gn`      | gn    | Sets a target's attribute, creating it if absent.     |
| `remove_attribute`                        | `gn`      | gn    | Removes an attribute from a target.                   |
| `add_literal_to_list`                     | `gn`      | AST   | Adds a literal to a target's list attribute.          |
| `append_to_target`                        | `gn`      | AST   | Appends code to the end of a target's body.           |
| `add_import`                              | `gn`      | AST   | Adds an `import()` to the top of a gn file.           |
| `add_literal_to_variable`                 | `gn`      | AST   | Appends a literal to a file-scope list variable.      |
| `subtract_literal_from_variable`          | `gn`      | AST   | Subtracts a literal from a file-scope list variable.  |
| `set_blink_runtime_enabled_feature_state` | `js`      | AST   | Sets a Blink runtime feature's `base_feature_status`. |
| `inline_chromium_src_override`            | `py`      | AST   | Injects `sys.path` setup and `chromium_src` loader.   |
| `add_import`                              | `ts`      | AST   | Adds an import to the top of a .ts file.              |
| `drop_custom_element_registration`        | `ts`      | AST   | Removes a WebUI element's `customElements.define`.    |

Use `plaster --help` to discover rewriters and read their full docs:

```sh
tools/cr/plaster.py --help                    # overview of commands and rewriters
tools/cr/plaster.py --help make_virtual       # docs for every namespace it is in
tools/cr/plaster.py --help cxx.make_virtual   # narrowed to the `cxx` namespace
```

### File-wide options

Besides `substitutions:`, a plaster file may set file-wide options at the top
level:

| Key                                            | Default | Description                                                                                   |
| ---------------------------------------------- | ------- | --------------------------------------------------------------------------------------------- |
| `blank_macros_for_ast_parsing`                 | `false` | Blank parse-blocking macros/conditionals before AST matching.                                 |
| `blank_string_adjacent_macros_for_ast_parsing` | `false` | Blank a macro directly adjacent to a string literal before AST matching.                      |
| `blank_metadata_header_macros`                 | `false` | Blank the Views `METADATA_HEADER`/`BEGIN_METADATA`/`END_METADATA` macros before AST matching. |

### Applying a plaster

To apply this plaster file, just run `plaster.py`:

```sh
tools/cr/plaster.py apply
```

Running `plaster.py` will cause the substitution to be applied in
`components/permissions/request_type.h`, and trigger the creation or update of
the corresponding patch file for this source. For example, it may produce a diff
file like this:

```patch
diff --git a/patches/components-permissions-request_type.h.patch b/patches/components-permissions-request_type.h.patch
new file mode 100644
index 00000000000..bec88027991
--- /dev/null
+++ b/patches/components-permissions-request_type.h.patch
@@ -0,0 +1,20 @@
+diff --git a/components/permissions/request_type.h b/components/permissions/request_type.h
+--- a/components/permissions/request_type.h
++++ b/components/permissions/request_type.h
+@@ -... @@ enum class RequestType {
+   ...,
+   kStorageAccess,
+   kWindowManagement,
+-  kMaxValue = kWindowManagement,
++  kWidevine,
++  kBraveEthereum,
++  kBraveSolana,
++  kBraveOpenAIChat,
++  kBraveGoogleSignInPermission,
++  kBraveCardano,
++  kBraveMinValue = kWidevine,
++  kBraveMaxValue = kBraveCardano,
++  kMaxValue = kBraveCardano,
+ };
```

So at the end, you get a regular patch, and everything works as usual with how
our Brave machinery handles patch files.

There is also `plaster check`, which is a dry-run mode of `plaster apply`.

### Starlark plasters

A plaster may instead be a Starlark file, `rewrite/<path>.star`, written in the
vocabulary of the prototype in [`tools/plaster`](../tools/plaster/README.md). A
source has one plaster, YAML or Starlark. `plaster.py apply` and
`plaster.py check` find Starlark plasters as they find YAML ones, and have the
prototype apply them, through `tools/plaster/run_plaster.py`, which builds it
under `out/plaster` on first use. The prototype writes the source, the patch and
the `.patchinfo` as `plaster.py` does for a YAML plaster.

### Best practices

See
https://github.com/brave-experiments/brave-core-tools/blob/master/docs/best-practices/plaster.md
