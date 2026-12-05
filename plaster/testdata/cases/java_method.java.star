java.type("Foo",
    # After the `super(...)` call.
    java.constructor(params = ["Context"], prepend = "BraveFoo.init(context);"),
    java.constructor(params = [], visibility = "package"),
    java.method("isEnabled",
        visibility = "protected",
        return_if = "BraveFoo.isDisabled(profile)",
        return_value = "false",
    ),
    # Overloads, told apart by their parameter types.
    java.method("update", params = ["int"], append = "BraveFoo.onUpdate(value);"),
    java.method("update", params = ["Map<String, Integer>", "Bundle"], add_modifiers = "synchronized"),
    java.method("onStop", prepend = "BraveFoo.onStop();"),
)
