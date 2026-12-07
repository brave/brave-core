# Exercises gn.target("lib").
gn.target(
    "lib",
    set = {
        "allow_unsafe": True,
        # Past 80 columns on one line, so one item per line.
        "sources": ["//brave/third_party/rust/foo/v1/crate/src/brave_override_lib.rs"],
    },
    # The blank line it leaves behind goes too.
    remove = ["testonly"],
)
