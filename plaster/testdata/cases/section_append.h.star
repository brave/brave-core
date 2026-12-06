# Before the next section, a blank line apart.
cxx.type(
    "Foo",
    # Exercises cxx.section("public").
    cxx.section("public", append = "void Brave();\nvoid AlsoBrave();\n"),
)

# Public is the last section: before the closing brace.
cxx.type(
    "Last",
    # Exercises cxx.section("public").
    cxx.section("public", append = "void Brave();"),
)

# A nested type's members take its own indentation.
cxx.type(
    "Inner",
    # Exercises cxx.section("public").
    cxx.section("public", append = "void Brave();"),
    friend = "class Brave",
)
