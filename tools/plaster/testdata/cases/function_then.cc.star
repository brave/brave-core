# A void function: the body runs in a lambda, then Brave's code.
cxx.function("Register", then = "RegisterBrave();")

# The result keeps the function's return type, qualifier included.
cxx.function("Foo::Get", then = "Check(result);\nreturn result;", result_var = "result")

# A trailing return type is the lambda's.
cxx.function("Foo::Make", then = "Track(made.get());\nreturn made;", result_var = "made")

# An explicit return type overrides the function's.
cxx.function("Foo::Count", then = "Log(count);\nreturn count;", result_var = "count", return_type = "long")

# A method defined in its class keeps its indentation.
cxx.function("SetUp", then = "BraveSetUp();")
