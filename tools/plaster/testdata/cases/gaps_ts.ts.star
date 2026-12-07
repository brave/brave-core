ts.type(
    "AppElement",
    ts.properties(
        # Brave has no Chrome Labs.
        ts.object_key("chromeLabs", remove()),
    ),
    # Nothing opens Chrome Labs in Brave.
    ts.method("onChromeLabsClick_", disable()),
)

# Brave has no legacy mode.
ts.enum("LegacyMode", remove())

# Nothing links to Chrome Labs in Brave.
ts.variable("CHROME_LABS_URL", remove())
