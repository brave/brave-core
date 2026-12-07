cxx.type(
    "Navigator",
    # Brave's navigator overrides the overload taking flags only.
    cxx.method("Navigate", signature = "const GURL&, int", add = cxx.VIRTUAL),
)
