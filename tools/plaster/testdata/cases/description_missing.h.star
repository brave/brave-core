# A scope holding others needs no description.
cxx.type(
    "Foo",
    cxx.method("Run", add = cxx.VIRTUAL),
)

# A blank line detaches a comment from the call below it.

cxx.type("Bar", friend = "class BraveBar")
