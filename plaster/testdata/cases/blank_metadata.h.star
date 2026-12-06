# Matched with `METADATA_HEADER` read as a declaration.
cxx.type(
    "Button",
    # Exercises cxx.section("protected").
    cxx.section("protected", prepend = "void BraveOnPaint();"),
    # Exercises cxx.method("OnPaint").
    cxx.method("OnPaint", make_virtual = True),
)
