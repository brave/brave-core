# `virtual` would be inserted inside the text the regex replaces.
cxx.type(
    "Foo",
    # Exercises cxx.method("Bar").
    cxx.method("Bar", make_virtual = True),
    # Exercises re.match(" void Bar").
    re.match(re.literal(" void Bar"), replace = " int Bar"),
)
