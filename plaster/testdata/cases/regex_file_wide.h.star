# The last resort: a regex over the whole file.
re.match(re.pattern(r"\bIDS_OLD\b"), replace = "IDS_NEW", expect = "1+")
