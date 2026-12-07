# Both overloads, each after its attributes.
cxx.type(
    "AppMenu",
    # Exercises cxx.method("RunMenu").
    cxx.method("RunMenu", add = cxx.VIRTUAL, expect = 2),
)
