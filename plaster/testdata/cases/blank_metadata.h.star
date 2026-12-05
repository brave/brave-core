# Matched with `METADATA_HEADER` read as a declaration.
cxx.type("Button",
    cxx.section("protected", prepend = "void BraveOnPaint();"),
    cxx.method("OnPaint", make_virtual = True),
)
