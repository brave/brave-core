# The first prologue.
# The second, which YAML places above the first.
cxx.function("Foo::Run", prepend = snippet("""
    BraveSecond();
    // Indented by the author to compensate for a fixed indent.
    BraveFirst(value);
"""))

# An early return with a value.
cxx.function("Foo::IsEnabled", prepend = "if (IsBraveForced()) return true;")
