java.type(
    "ToolbarManager",
    # BraveToolbarManager reads the Brave setting under its own name.
    java.field("mShowHomeButton", rename = "mShowBraveHomeButton"),
    # Brave records which answer the home button gets.
    java.method("isHomeButtonEnabled", before_return = "BraveToolbarMetrics.recordHomeButtonQuery();"),
    java.method(
        "recordToolbarShown",
        # Brave sends no user actions upstream records.
        java.statement("RecordUserAction.record", disable = True),
        # Brave's tracker wants the activity first.
        java.call("mTracker.notifyEvent", add_argument = "mActivity", argument_position = 0),
    ),
    # Brave has no legacy toolbar.
    java.method("showLegacyToolbar", remove = True),
)
