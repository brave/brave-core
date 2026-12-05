# The first prologue.
# The second, which YAML places above the first.
cxx.function("Foo::Run", prepend = "BraveSecond();\n// Indented by the author to compensate for a fixed indent.\nBraveFirst(value);")

# An early return with a value.
cxx.function("Foo::IsEnabled", return_if = "IsBraveForced()", return_value = "true")
