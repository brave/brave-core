java.type(
    "MediaSessionHelper",
    java.method(
        "observe",
        # Two anonymous classes of one type, told apart by their arguments.
        java.anonymous(
            "WebContentsObserver",
            # Exercises java.method("didFinishNavigationInPrimaryMainFrame").
            java.method(
                "didFinishNavigationInPrimaryMainFrame",
                prepend = "if (navigation.hasCommitted()) mBraveObserver.changed();",
            ),
            args = "mWebContents",
            append = "\n@Override\npublic void wasHidden() {}",
        ),
    ),
)
