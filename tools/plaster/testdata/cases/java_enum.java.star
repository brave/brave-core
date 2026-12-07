java.type(
    "Foo",
    # Exercises java.enum("Inline").
    java.enum("Inline", add_entries = "BRAVE"),
    # Exercises java.enum("Page").
    java.enum(
        "Page",
        # Exercises java.constructor().
        java.constructor(params = ["int"], append = "BraveFoo.onPage(id);"),
        add_entries = ["BRAVE(2)", "SHIELDS(3)"],
    ),
    # Exercises java.enum("Trailing").
    java.enum("Trailing", add_entries = ["THREE"]),
)
