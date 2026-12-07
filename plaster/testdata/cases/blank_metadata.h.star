# Matched with `METADATA_HEADER` read as a declaration.
cxx.type(
    "Button",
    # Exercises cxx.section(cxx.PROTECTED).
    cxx.section(cxx.PROTECTED, prepend = "void BraveOnPaint();"),
    # Exercises cxx.method("OnPaint").
    cxx.method("OnPaint", make_virtual = True),
)
