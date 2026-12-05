# A scope holding others needs no description.
cxx.type("Foo",
    cxx.method("Run", make_virtual = True),
    # A blank line detaches a comment from the call below it.

    cxx.method("Stop", make_virtual = True),
)
