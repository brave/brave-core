# Aligned with the first statement, not with the `#if` at column 0.
cxx.function("IsEnabled", prepend = "if (IsBraveForced()) return true;")

# Exercises cxx.function("Run").
cxx.function("Run", prepend = "if (value < 0) return;")

# A method defined in its class is indented one level further.
cxx.function("SetUp", prepend = "BraveSetUp();\nif (skip_) {\n  return;\n}")
