# `virtual` would be inserted inside the text the regex replaces.
cxx.type(
    "Foo",
    # Exercises cxx.method("Bar").
    cxx.method("Bar", add = cxx.VIRTUAL),
    # Exercises re.match(" void Bar").
    re.match(re.literal(" void Bar"), replace = " int Bar"),
)
