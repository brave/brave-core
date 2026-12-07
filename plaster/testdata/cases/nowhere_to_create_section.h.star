# Foo has neither a protected nor a private section.
cxx.type(
    "Foo",
    # Exercises cxx.section(cxx.PROTECTED).
    cxx.section(cxx.PROTECTED, prepend = "void Hook();"),
)
