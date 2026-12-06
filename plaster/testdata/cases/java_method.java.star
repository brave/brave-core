java.type(
    "Foo",
    # After the `super(...)` call.
    java.constructor(params = ["Context"], prepend = "BraveFoo.init(context);"),
    # Exercises java.constructor().
    java.constructor(params = [], visibility = "package"),
    # Exercises java.method("isEnabled").
    java.method(
        "isEnabled",
        visibility = "protected",
        return_if = "BraveFoo.isDisabled(profile)",
        return_value = "false",
    ),
    # Overloads, told apart by their parameter types.
    java.method("update", params = ["int"], append = "BraveFoo.onUpdate(value);"),
    # Exercises java.method("update").
    java.method("update", params = ["Map<String, Integer>", "Bundle"], add_modifiers = "synchronized"),
    # Exercises java.method("onStop").
    java.method("onStop", prepend = "BraveFoo.onStop();"),
)
