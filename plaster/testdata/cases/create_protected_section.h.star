# Foo has no protected section, so one opens before the private one.
cxx.type(
    "Foo",
    # Exercises cxx.section(cxx.PROTECTED).
    cxx.section(cxx.PROTECTED, prepend = "virtual void Hook() = 0;"),
)
