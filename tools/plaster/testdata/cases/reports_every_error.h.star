# Every failing scope is reported, not only the first.
cxx.type(
    "Foo",
    # Exercises cxx.method("Missing").
    cxx.method("Missing", add = cxx.VIRTUAL),
    # Exercises cxx.method("AlsoMissing").
    cxx.method("AlsoMissing", add = cxx.VIRTUAL),
    friend = "class Baz",
)
