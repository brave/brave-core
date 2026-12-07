java.type(
    "Activity",
    # Brave's handler runs after upstream's, which becomes private.
    java.method(
        "onTabStateInitialized",
        rename_to_impl = "onTabStateInitialized_ChromiumImpl",
        impl_visibility = java.PRIVATE,
        wrapper = "onTabStateInitialized_ChromiumImpl();\nonTabStateInitializedHandler();",
    ),
    # Brave can turn multi-window navigation off.
    java.method(
        "isLinkNavigationSupported",
        rename_to_impl = "isLinkNavigationSupportedChromiumImpl",
        wrapper = "if (!BraveMultiWindowUtils.shouldEnableMultiWindows()) return false;\nreturn isLinkNavigationSupportedChromiumImpl(activity);",
    ),
)
