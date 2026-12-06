cxx.function(
    "Widget::Draw",
    # In one function, so scoped to it.
    re.match(re.pattern(r"Paint\(kRed\);"), replace = "Paint(kBrave);"),
)

cxx.type(
    "Widget",
    # In a class, so scoped to it.
    re.match(re.pattern(r"int value_ = 1;"), replace = "int value_ = 2;"),
)

# In an overload, whose name binds twice, so left unscoped.
re.match(re.pattern(r"Refresh\(a\);(?=\n\}\n\nvoid Update\(double)", fancy = True), replace = "RefreshBrave(a);")

# Looking past the function's end, so left unscoped.
re.match(re.pattern(r"Finish\(\);(?=\n\}\n)", fancy = True), replace = "FinishBrave();")
