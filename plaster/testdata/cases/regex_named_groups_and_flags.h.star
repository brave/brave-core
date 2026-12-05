# `dotall` lets `.` cross the line break inside the first call.
re.match(
    re.pattern(r"Add\((?P<arg>.*?)\);", dotall = True),
    replace = "AddBrave(${arg});",
    expect = 2,
)
