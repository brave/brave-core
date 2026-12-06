java.type(
    "ToolbarManager",
    java.method(
        "updateButtonVisibility",
        # BraveToolbarManager calls it outside tests.
        java.annotation("VisibleForTesting", remove = True),
    ),
    java.field(
        "mVariant",
        # Brave adds a third toolbar variant.
        java.annotation("IntRange", replace = "@IntRange(from = 0, to = 3)"),
    ),
    java.field(
        "mTab",
        java.annotation(
            "SuppressWarnings",
            # BraveToolbarManager reads it by reflection.
            re.match(re.literal("\"unused\""), replace = "{\"unused\", \"FieldCanBeLocal\"}"),
        ),
    ),
)
