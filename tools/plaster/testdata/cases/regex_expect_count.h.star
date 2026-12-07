cxx.type(
    "Foo",
    # Exercises re.match("kOld\\w").
    re.match(re.pattern(r"kOld\w"), replace = "kNew", expect = 3),
)
