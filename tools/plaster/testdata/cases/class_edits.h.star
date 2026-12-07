# Every scope names upstream's spelling, whatever the type is renamed to.
cxx.type(
    "Foo",
    # Exercises cxx.method("Bar").
    cxx.method("Bar", add = cxx.VIRTUAL),
    # Exercises cxx.method("~Foo").
    cxx.method("~Foo", add = cxx.VIRTUAL),
    # Foo already has a protected section, so the member goes at its head.
    cxx.section(cxx.PROTECTED, prepend = "virtual void Hook() = 0;"),
    rename = "Foo_ChromiumImpl",
    friend = "class Foo",
)
