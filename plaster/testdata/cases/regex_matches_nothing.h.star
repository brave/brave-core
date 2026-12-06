cxx.type(
    "Bar",
    # Exercises re.match("kOldB").
    re.match(re.literal("kOldB"), replace = "kNewB"),
)
