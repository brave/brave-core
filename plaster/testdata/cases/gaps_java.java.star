java.type(
    "Modes",
    # BraveModes extends the enum under its own name.
    java.enum("Mode", rename = "ModeChromium"),
    java.method(
        "icon",
        java.switch(
            "mode",
            # Brave has one icon in dark mode.
            java.case("DARK", remove = True),
        ),
    ),
)
