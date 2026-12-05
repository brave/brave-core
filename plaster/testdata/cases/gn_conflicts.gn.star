gn.imports(add = ["//brave/browser/sources.gni"])
gn.target("browser",
    # No `if (is_win)`, and no assignment to open one after.
    gn.condition("is_win", add = {"deps": "brave_win_deps"}),
    # Only a conditional assigns `deps`.
    add = {"deps": "brave_deps"},
)
