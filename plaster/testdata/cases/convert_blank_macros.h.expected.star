cxx.type(
    "Delegate",
    # Scopes are always matched with macros blanked.
    cxx.method("Run", add = cxx.VIRTUAL),
)
