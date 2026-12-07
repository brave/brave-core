cxx.function(
    "Foo::Bar",
    # Python accepts a literal `{` and an escaped space.
    re.match(re.pattern(r"(void\ Foo::Bar\(int a\) \{\n)"), replace = "${1}  Brave(a);\n"),
)

# A named group, `\g<name>` and count 0.
re.match(re.pattern(r"k(?P<name>One|Two) = (\d)"), replace = "k${name} = ${2} + 1", expect = "1+")
