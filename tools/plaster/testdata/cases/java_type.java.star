# Exercises java.type("Foo").
java.type(
    "Foo",
    # Only the nested class, not the outer one.
    java.type("Inner", add = java.FINAL),
    # Public, not final, so Brave can subclass it.
    visibility = java.PUBLIC,
    drop = java.FINAL,
    extends = "BraveBase",
    add_implements = ["Closeable", "AutoCloseable"],
    # A blank line the code ends or opens with sets it apart.
    prepend = "private boolean mBraveFlag;\n\n",
    append = "\nvoid braveExtra() {}",
)

# Exercises java.type("Bare").
java.type(
    "Bare",
    add = [java.ABSTRACT],
    extends = "BraveBare",
    add_implements = "Runnable",
)
