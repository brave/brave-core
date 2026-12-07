# Exercises cxx.struct("Foo").
cxx.struct(
    "Foo",
    # Exercises cxx.method("Bar").
    cxx.method("Bar", add = cxx.VIRTUAL),
    friend = "class Brave",
)

# Exercises cxx.union("Qux").
cxx.union("Qux", rename = "Qux_ChromiumImpl")
