# Only a protected section is created when missing.
cxx.type(
    "Foo",
    # Exercises cxx.section("public").
    cxx.section("public", append = "void Brave();"),
)
