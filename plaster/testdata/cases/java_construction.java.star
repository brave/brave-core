java.type(
    "Foo",
    # Each site in `build`, not the field's; never the type arguments.
    java.method(
        "build",
        # Exercises java.construction("Menu").
        java.construction("Menu", replace = "BraveMenu", expect = 3),
    ),
)

# The fully qualified name constructs a type without an import.
java.construction("Holder", replace = "org.chromium.chrome.browser.BraveHolder")
