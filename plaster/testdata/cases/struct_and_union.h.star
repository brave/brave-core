# Exercises cxx.struct("Foo").
cxx.struct(
    "Foo",
    # Exercises cxx.method("Bar").
    cxx.method("Bar", make_virtual = True),
    friend = "class Brave",
)

# Exercises cxx.union("Qux").
cxx.union("Qux", rename = "Qux_ChromiumImpl")
