# `prepend` is part of the wrapped body, so `then` runs after its return.
cxx.function("Foo::Inside", prepend = "if (skip_) return;", then = "Log();")

# `before` runs ahead of the wrapped body, so its return skips `then`.
cxx.function("Foo::Outside", before = "if (skip_) return;", then = "Log();")
