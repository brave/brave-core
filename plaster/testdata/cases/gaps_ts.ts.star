ts.type(
    "AppElement",
    ts.properties(
        # Brave has no Chrome Labs.
        ts.object_key("chromeLabs", remove = True),
    ),
    # Nothing opens Chrome Labs in Brave.
    ts.method("onChromeLabsClick_", disable = True),
)
