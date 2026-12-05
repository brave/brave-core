# Only the `Foo` followed by `Bar`.
re.match(re.pattern(r"Foo(?=Bar)", fancy = True), replace = "Baz")
