# Both actions anchor on the one private section.
cxx.type(
    "Foo",
    # Exercises cxx.section(cxx.PROTECTED).
    cxx.section(cxx.PROTECTED, prepend = "virtual void Hook() = 0;"),
    friend = "class Qux",
)
