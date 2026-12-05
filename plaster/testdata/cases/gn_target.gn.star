gn.imports(add = ["//brave/browser/sources.gni"])
gn.target("browser",
    # Into the existing `if`, at its end.
    gn.condition("is_android", add = {"deps": "brave_android_deps"}),
    type = "source_set",
    # After the list's assignment, in order.
    add = {"deps": ["brave_deps", "more_brave_deps"]},
    extend = {"configs": "brave_config"},
)
gn.target("other",
    # A new `if`, after the list's assignment.
    gn.condition("is_win", add = {"sources": "brave_win_sources"}),
    # A list the target does not assign yet.
    add = {"public_deps": "brave_public_deps"},
)
