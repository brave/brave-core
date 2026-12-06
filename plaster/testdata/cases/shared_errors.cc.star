# Code before a return that shares its line, or that an `if` holds without
# braces, would change what runs.
cxx.function(
    "Pick",
    # Its line holds another statement.
    cxx.statement("Log();", disable = True),
    before_return = "Record();",
)
