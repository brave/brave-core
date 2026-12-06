# Both blocks gated on the flag.
gn.condition("enable_desktop_android_extensions", set_condition = "is_android && enable_extensions_core", expect = 2)

# Built as a component, so its symbols are exported.
gn.target("permissions_common", retype = "component")

# Not on Android, unless desktop Android.
gn.condition(
    "enable_service_discovery",
    # Scoped to the block.
    re.match(re.pattern(r"mdns\.cc"), replace = "brave_mdns.cc"),
    add_and = "(!is_android || is_desktop_android)",
)

gn.template(
    "brave_template",
    # `&&` binds tighter, so the condition is parenthesised.
    gn.condition("is_win || is_mac", add_and = "!is_official_build"),
)
