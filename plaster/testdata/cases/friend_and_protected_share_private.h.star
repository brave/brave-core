# Both actions anchor on the one private section.
cxx.type(
    "Foo",
    # Exercises cxx.section("protected").
    cxx.section("protected", prepend = "virtual void Hook() = 0;"),
    friend = "class Qux",
)
