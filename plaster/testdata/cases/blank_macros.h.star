# Matched with the export macros and the `#if` in the base list blanked.
cxx.type("Widget", friend = "class BraveWidget")
cxx.type("Delegate",
    cxx.method("Run", make_virtual = True),
)
