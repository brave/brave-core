py.function(
    "build",
    # In one function, so scoped to it.
    re.match(re.pattern(r"return \['a'\]"), replace = "return ['a', 'b']"),
)

py.type(
    "Widget",
    py.method(
        "render",
        # In one method, decorated or not, so scoped to it, within its class.
        re.match(re.pattern(r"paint\('red'\)"), replace = "paint('brave')"),
    ),
    # In a setter, whose name binds twice, so scoped to the class.
    re.match(re.pattern(r"self\._value = value"), replace = "self._value = value + 1"),
)
