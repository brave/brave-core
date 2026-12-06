java.type(
    "Foo",
    # Only the call in `b`.
    java.method(
        "b",
        # Exercises re.match("\"upstream\"").
        re.match(re.literal("\"upstream\""), replace = "\"brave\""),
    ),
)
