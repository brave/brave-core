java.type("Foo",
    java.field("mValue", drop_modifiers = "final"),
    java.method("update", prepend = "Brave.update();"),
    java.method("run", prepend = "Brave.run();"),
    java.method("missing", prepend = "Brave.missing();"),
    visibility = "public",
)
