# Foo has no protected section, so one opens before the private one.
cxx.type("Foo",
    cxx.section("protected", prepend = "virtual void Hook() = 0;"),
)
