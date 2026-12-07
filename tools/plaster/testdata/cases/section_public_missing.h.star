# Only a protected section is created when missing.
cxx.type(
    "Foo",
    # Exercises cxx.section(cxx.PUBLIC).
    cxx.section(cxx.PUBLIC, append = "void Brave();"),
)
