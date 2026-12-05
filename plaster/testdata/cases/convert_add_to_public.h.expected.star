cxx.type("Foo",
    # The first Brave method.
    # The second, which YAML appends after the first.
    cxx.section("public", append = "void First();\nvoid Second();\n"),
)
