# Before the after_function_impl, so inside its lambda.
# Log after the body.
cxx.function("Foo::Inside", prepend = "if (skip_) return;", then = "Log();")

# Log after the body, keeping its value.
# After the after_function_impl, so ahead of its lambda.
cxx.function("Foo::Outside", before = "if (skip_) return false;", then = snippet("""
    Log(result);
    return result;
"""), result_var = "result")
