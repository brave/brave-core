# Foo has neither a protected nor a private section.
cxx.type(
    "Foo",
    # Exercises cxx.section("protected").
    cxx.section("protected", prepend = "void Hook();"),
)
