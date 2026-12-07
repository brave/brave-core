# Both land in the one section the plaster creates.
cxx.type(
    "Foo",
    # Exercises cxx.section(cxx.PROTECTED).
    cxx.section(cxx.PROTECTED, prepend = "virtual void First() = 0;", append = "virtual void Last() = 0;"),
)
