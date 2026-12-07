ts.function(
    "build",
    # In one function, so scoped to it.
    re.match(re.pattern(r"return \['a'\];"), replace = "return ['a', 'b'];"),
)

ts.type(
    "Widget",
    ts.method(
        "render",
        # In one method, so scoped to it, within its class.
        re.match(re.pattern(r"paint\('red'\);"), replace = "paint('brave');"),
    ),
    # In a setter, whose name binds twice, so scoped to the class.
    re.match(re.pattern(r"this\.value_ = value;"), replace = "this.value_ = value + 1;"),
)
