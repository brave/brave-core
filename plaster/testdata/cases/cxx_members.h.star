# Brave's widget subclasses this and is tested on its internals.
cxx.type(
    "Widget",
    # Brave's subclass counts differently.
    cxx.method("GetCount", make_virtual = True, drop_const = True),
    # The count is set after construction.
    cxx.field("count_", drop_const = True),
    # Brave's view, in place of the upstream one.
    change_base = {"views::View": "BraveView"},
    friend_test = [("BraveWidgetTest", "Count"), ("BraveWidgetTest", "Reset")],
)
