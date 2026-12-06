cxx.type(
    "Foo",
    # Exercises cxx.method("Bar").
    cxx.method("Bar", make_virtual = True),
)
