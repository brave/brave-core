# Both scopes match the one struct.
cxx.type("Foo", rename = "Foo_ChromiumImpl")

# Exercises cxx.method("Bar").
cxx.struct("Foo", cxx.method("Bar", add = cxx.VIRTUAL))
