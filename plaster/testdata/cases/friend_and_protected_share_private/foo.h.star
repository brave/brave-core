# Both actions anchor on the one private section.
cxx.type("Foo",
    cxx.section("protected", add_member = "virtual void Hook() = 0;"),
    friend = "class Qux",
)
