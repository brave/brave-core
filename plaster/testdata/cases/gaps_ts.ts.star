ts.type(
    "AppElement",
    ts.properties(
        # Brave has no Chrome Labs.
        ts.object_key("chromeLabs", remove = True),
    ),
    # Nothing opens Chrome Labs in Brave.
    ts.method("onChromeLabsClick_", disable = True),
)

# Brave has no legacy mode.
ts.enum("LegacyMode", remove = True)

# Nothing links to Chrome Labs in Brave.
ts.variable("CHROME_LABS_URL", remove = True)
