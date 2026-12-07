cxx.type(
    "Foo",
    # The first Brave method.
    # The second, which YAML appends after the first.
    cxx.section(cxx.PUBLIC, append = ["void First();", "void Second();\n"]),
)
