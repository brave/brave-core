cxx.namespace(
    "brave",
    cxx.namespace(
        cxx.ANONYMOUS,
        # Brave's scheme, last.
        cxx.initialiser("kSchemes", append_element = "\"brave\""),
    ),
    cxx.function(
        "Widget::Build",
        # Brave has no none type either.
        cxx.condition("type == kNone", add_or = "IsBraveNone(type)"),
        # Brave's views.
        cxx.construction("View", replace = "BraveView", expect = 2),
        # Brave's copy item follows upstream's.
        cxx.call(
            "menu_->AddItem",
            where_arg = "IDS_COPY",
            insert_after = "menu_->AddItem(IDS_BRAVE_COPY, kBraveCopy);",
        ),
        # Brave's menu takes its pasting item's icon.
        cxx.call("menu_->AddItem", where_arg = "IDS_PASTE", add_argument = "kPasteIcon"),
        # Brave's types, ahead of `default`.
        cxx.switch(
            "type",
            # Brave's A shares A's handling, which Brave records.
            cxx.case("kA", add_entries = "kBraveA", prepend = "RecordBrave(kA);"),
            add_case = snippet("""
                case kBraveC:
                case kBraveD:
                  return 4;
            """),
        ),
        # The callback reads Brave's state.
        cxx.closure("callback", add_capture = "&state"),
        # Brave's pairs replace upstream's first.
        cxx.initialiser("kMap", replace_element = {"{1, 2}": "{1, 5}"}, append_element = "{5, 6}"),
        # Nothing to log in Brave.
        cxx.statement("LOG(INFO) <<", remove()),
    ),
)
cxx.type(
    "Holder",
    # Brave counts more.
    cxx.field("count_", set_value = "4"),
    # Brave starts ready.
    cxx.field("ready_", set_value = "true", insert_after = "bool brave_ready_ = false;"),
)
