# Foo has neither a protected nor a private section.
cxx.type("Foo",
    cxx.section("protected", prepend = "void Hook();"),
)
