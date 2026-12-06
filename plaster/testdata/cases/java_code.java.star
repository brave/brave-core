java.type(
    "Menu",
    # Brave's libraries load first.
    java.static_block(prepend = "BraveLibraryLoader.load();"),
    java.method(
        "build",
        # The clean-link item follows the copy-link one.
        java.call(
            "linkGroup.add",
            where_arg = "createListItem(Item.COPY_LINK_ADDRESS)",
            insert_after = "linkGroup.add(createListItem(Item.COPY_CLEAN_LINK));",
        ),
        # A group is never only a header in Brave.
        java.statement(
            "boolean onlyHeader = mGroup.getChildrenCount() == 1;",
            replace = "boolean onlyHeader = false;",
        ),
        # Chrome pages install no web app.
        java.condition("controller == null", add_or = "isChromeScheme()"),
        # Nor does Brave's NTP, which binds tighter than `||`.
        java.condition(
            "isAddToHomeIntentSupported() && !isNativePage",
            add_and = "!isBraveNtp() || isDebug()",
            prepend = "BraveMenu.onShow();",
        ),
        # Brave keeps the view, logging it instead.
        java.call("mView.setVisibility", replace_callee = "BraveViewUtils.setVisibility", add_argument = "mView"),
        # By its start, a statement spanning lines.
        java.statement("mHandler.post(", insert_before = "BraveMenu.count();"),
        # Nothing to log in Brave.
        java.statement("Log.i(TAG, \"built\");", remove = True),
    ),
)
