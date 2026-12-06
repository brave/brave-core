# Both overloads, each after its attributes.
cxx.type(
    "AppMenu",
    # Exercises cxx.method("RunMenu").
    cxx.method("RunMenu", make_virtual = True, expect = 2),
)
