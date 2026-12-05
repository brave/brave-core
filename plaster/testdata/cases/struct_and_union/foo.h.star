cxx.struct("Foo",
    cxx.method("Bar", make_virtual = True),
    friend = "class Brave",
)
cxx.union("Qux", rename = "Qux_ChromiumImpl")
