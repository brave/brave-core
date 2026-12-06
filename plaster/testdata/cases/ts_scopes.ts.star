# Joins the named imports from lit, and imports from a module not yet
# imported in a statement of their own.
ts.imports(add_named = {
    "//resources/lit/v3_0/lit.rollup.js": "nothing",
    "chrome://resources/js/cr.js": ["sendWithPromise", "addWebUiListener"],
})

# After the member named.
ts.interface("Prefs", add_members = ["aiChatSynced: boolean;"], after = "tabsSynced")

# After the last entry, which has no trailing comma.
ts.enum("SelectableType", add_entries = ["AI_CHAT = 2"])

# The array's elements.
ts.variable("synced", append_element = "'aiChatSynced'", remove_element = "'readingListSynced'")

ts.function(
    "getPrefs",
    # After the key, in the object's trailing comma style.
    ts.object_key("tabsSynced", insert_after = ["aiChatSynced: true"]),
)

# A handler at the end of the class.
ts.type(
    "SyncControlsElement",
    # After the properties the class declares.
    ts.properties(add = {"aiChatEnabled_": "{type: Boolean}"}),
    # Above the method's doc comment.
    ts.method(
        "connectedCallback",
        # Replaced whole.
        ts.statement("const options", replace = "const options = {passive: false};"),
        # The options passed on.
        ts.call("this.addEventListener", add_argument = "options"),
        # Within the method only.
        re.match(re.pattern(r"isGuest"), replace = "isBraveGuest"),
        insert_before = "protected accessor aiChatEnabled_: boolean = false;\n\n",
    ),
    # Ahead of what the method returns.
    ts.method("disabled_", prepend = snippet("""
        if (!this.syncPrefs) {
          return true;
        }
    """)),
    add_members = ["\nprivate onChange_() {}"],
)
