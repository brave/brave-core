java.type("Strings",
    java.method("name",
        # Brave's types, ahead of `default`.
        java.switch("type",
            # Brave records the shared types.
            java.case("Type.B", prepend = "BraveStrings.record(type);"),
            # Brave's type shares A's string.
            java.case("Type.A", add_label = "Type.BRAVE_A"),
            add_case = {"Type.BRAVE, Type.SHIELDS": "return R.string.brave;"},
        ),
    ),
    java.method("icon",
        # Arrow cases, after the last.
        java.switch("type",
            # Brave's B shares B's icon.
            java.case("Type.B", add_label = "Type.BRAVE_B"),
            add_case = {
            "Type.BRAVE": "R.drawable.brave;",
            "Type.SHIELDS": "int id = R.drawable.shields;\nyield id;",
            },
        ),
    ),
)
