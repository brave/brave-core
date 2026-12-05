java.type("Foo",
    # Only the call in `b`.
    java.method("b",
        re.match(re.literal("\"upstream\""), replace = "\"brave\""),
    ),
)
