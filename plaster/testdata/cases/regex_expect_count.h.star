cxx.type("Foo",
    re.match(re.pattern(r"kOld\w"), replace = "kNew", expect = 3),
)
