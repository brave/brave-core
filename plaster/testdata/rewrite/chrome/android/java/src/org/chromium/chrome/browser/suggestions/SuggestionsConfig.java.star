java.type("SuggestionsConfig",
    # We want 15 tiles for Brave NTP.
    java.field("MAX_TILE_COUNT",
        re.match(re.literal("8;"), replace = "15;  // We want 15 tiles for Brave NTP"),
    ),
)
