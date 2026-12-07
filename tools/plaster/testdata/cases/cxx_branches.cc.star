cxx.function(
    "Tabs::Layout",
    # Brave's tabs lay out first horizontally.
    cxx.else_of("vertical_", prepend = "BraveLayout();"),
    # Each tab records its layout.
    cxx.loop("const auto& tab : tabs_", prepend = "RecordLayout(tab);"),
    cxx.loop(
        "!done_",
        # Brave counts the steps.
        cxx.statement("Step();", insert_after = "++steps_;"),
    ),
)

# After everything it describes, so the parser reads the file.
cxx.metadata("Tabs", move = cxx.END_OF_FILE)
