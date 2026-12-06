# Exercises java.type("Foo").
java.type(
    "Foo",
    # Exercises java.field("mValue").
    java.field("mValue", add_annotation = "VisibleForTesting"),
    # Exercises java.method("getName").
    java.method("getName", remove_annotation = ["VisibleForTesting", "@Nullable"]),
    # Exercises java.method("run").
    java.method("run", add_annotation = "@SuppressWarnings(\"unused\")"),
    add_annotation = "@SuppressWarnings(\"Brave\")",
)
