# Foo has no protected section, so one opens before the private one.
cxx.type(
    "Foo",
    # Exercises cxx.section("protected").
    cxx.section("protected", prepend = "virtual void Hook() = 0;"),
)
