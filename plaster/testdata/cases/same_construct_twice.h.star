# Both scopes match the one struct.
cxx.type("Foo", rename = "Foo_ChromiumImpl")
cxx.struct("Foo", cxx.method("Bar", make_virtual = True))
