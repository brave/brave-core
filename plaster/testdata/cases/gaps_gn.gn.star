# Brave has no Chrome Labs.
gn.template("chrome_labs_bundle", remove = True)

gn.target(
    "browser",
    # Brave builds the Windows sources elsewhere.
    gn.condition("is_win", remove = True),
)
