# Every failing scope is reported, not only the first.
cxx.type(
    "Foo",
    # Exercises cxx.method("Missing").
    cxx.method("Missing", make_virtual = True),
    # Exercises cxx.method("AlsoMissing").
    cxx.method("AlsoMissing", make_virtual = True),
    friend = "class Baz",
)
