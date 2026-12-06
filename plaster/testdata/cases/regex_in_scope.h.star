# Only Foo's text is searched, so Bar's `kOldA` is left alone.
cxx.type(
    "Foo",
    # Exercises re.match("kOld(\\w)").
    re.match(re.pattern(r"kOld(\w)"), replace = "kNew${1}", expect = 2),
)
