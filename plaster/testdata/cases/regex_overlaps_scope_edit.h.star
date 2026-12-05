# `virtual` would be inserted inside the text the regex replaces.
cxx.type("Foo",
    cxx.method("Bar", make_virtual = True),
    re.match(re.literal(" void Bar"), replace = " int Bar"),
)
