# Exercises java.type("Foo").
java.type(
    "Foo",
    # Exercises java.field("mValue").
    java.field("mValue", drop_modifiers = "final"),
    # Exercises java.method("update").
    java.method("update", prepend = "Brave.update();"),
    # Exercises java.method("run").
    java.method("run", prepend = "Brave.run();"),
    # Exercises java.method("missing").
    java.method("missing", prepend = "Brave.missing();"),
    visibility = java.PUBLIC,
)
