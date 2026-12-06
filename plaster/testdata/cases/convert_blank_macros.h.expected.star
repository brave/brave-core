cxx.type(
    "Delegate",
    # Scopes are always matched with macros blanked.
    cxx.method("Run", make_virtual = True),
)
