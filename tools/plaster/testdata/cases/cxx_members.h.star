# Brave's widget subclasses this and is tested on its internals.
cxx.type(
    "Widget",
    # Brave's subclass counts differently.
    cxx.method("GetCount", add = cxx.VIRTUAL, drop = cxx.CONST),
    # The count is set after construction.
    cxx.field("count_", drop = cxx.CONST),
    # Brave's view, in place of the upstream one.
    change_base = {"views::View": "BraveView"},
    friend_test = [("BraveWidgetTest", "Count"), ("BraveWidgetTest", "Reset")],
)
