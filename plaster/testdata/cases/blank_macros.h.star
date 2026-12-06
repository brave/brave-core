# Matched with the export macros and the `#if` in the base list blanked.
cxx.type("Widget", friend = "class BraveWidget")
cxx.type(
    "Delegate",
    # Exercises cxx.method("Run").
    cxx.method("Run", make_virtual = True),
)
