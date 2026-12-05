# Every failing scope is reported, not only the first.
cxx.type("Foo",
    cxx.method("Missing", make_virtual = True),
    cxx.method("AlsoMissing", make_virtual = True),
    friend = "class Baz",
)
