java.type(
    "ContextMenuItem",
    # Taking NUM_ENTRIES's value onwards, above its comment.
    java.intdef("Item", add_entries = ["COPY_CLEAN_LINK", "SHARE_CLEAN_LINK"]),
    # Without NUM_ENTRIES, after the last constant.
    java.intdef("ActionId", add_entries = ["BRAVE_BOOKMARK = 100", "BRAVE_SEARCH"]),
    # Listed ahead of NUM_ENTRIES, which the @IntDef lists too.
    java.intdef("Mode", add_entries = ["SYSTEM"]),
)
