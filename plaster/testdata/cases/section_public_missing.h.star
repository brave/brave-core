# Only a protected section is created when missing.
cxx.type("Foo",
    cxx.section("public", append = "void Brave();"),
)
