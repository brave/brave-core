# Foo is a class, so a struct scope does not match it.
cxx.struct("Foo", cxx.method("Bar", make_virtual = True))
