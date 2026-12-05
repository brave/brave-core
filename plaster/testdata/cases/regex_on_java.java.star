# Files without vocabulary can still be edited with regexes.
re.match(re.literal("private void bar"), replace = "protected void bar")
