java.type(
    "Outer",
    java.method(
        "draw",
        # In one method, so scoped to it.
        re.match(re.pattern(r"paint\(RED\);"), replace = "paint(BRAVE);"),
    ),
    java.type(
        "Inner",
        java.method(
            "go",
            # In an anonymous class's method, so scoped to the method holding it.
            re.match(re.pattern(r"step\(\);"), replace = "braveStep();"),
        ),
        # In a nested type, so scoped to it, within the outer one.
        re.match(re.pattern(r"int mValue = 1;"), replace = "int mValue = 2;"),
    ),
    # In an overload, whose name binds twice, so scoped to the type.
    re.match(re.pattern(r"refresh\(a\);(?=\n    \}\n\n    void update\(long)", fancy = True), replace = "refreshBrave(a);"),
)
