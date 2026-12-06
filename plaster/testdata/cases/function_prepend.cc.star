# Aligned with the first statement, not with the `#if` at column 0.
cxx.function("IsEnabled", return_if = "IsBraveForced()", return_value = "true")

# Exercises cxx.function("Run").
cxx.function("Run", return_if = "value < 0")

# A method defined in its class is indented one level further.
cxx.function("SetUp", prepend = "BraveSetUp();\nif (skip_) {\n  return;\n}")
