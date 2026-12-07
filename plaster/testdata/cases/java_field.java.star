java.type(
    "Tiles",
    # Exercises java.field("MAX_TILE_COUNT").
    java.field("MAX_TILE_COUNT", set_value = "12"),
    # Exercises java.field("mTiles").
    java.field(
        "mTiles",
        visibility = java.PROTECTED,
        drop_modifiers = "final",
        insert_after = "private @Nullable List<Tile> mBraveTiles;",
    ),
    # Exercises java.field("sName").
    java.field("sName", visibility = java.PUBLIC, set_value = "\"brave\""),
)
