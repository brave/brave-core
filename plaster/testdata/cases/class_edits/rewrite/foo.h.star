# Every scope names upstream's spelling, whatever the type is renamed to.
cxx.type("Foo",
    cxx.method("Bar", make_virtual = True),
    cxx.method("~Foo", make_virtual = True),
    # Foo already has a protected section, so the member goes at its head.
    cxx.section("protected", add_member = "virtual void Hook() = 0;"),
    rename = "Foo_ChromiumImpl",
    friend = "class Foo",
)
