# Do not format submodules.
text.file(
    # Ignore Brave's vendored third-party Rust code.
    text.region(
        "ignore = [",
        "]",
        append = snippet("""
            "brave/third_party/",
            "brave/tools/crates/vendor/",
        """),
    ),
    append = "skip_children = true  # Do not format submodules.",
)
