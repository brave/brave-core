# Both land in the one section the plaster creates.
cxx.type(
    "Foo",
    # Exercises cxx.section("protected").
    cxx.section("protected", prepend = "virtual void First() = 0;", append = "virtual void Last() = 0;"),
)
