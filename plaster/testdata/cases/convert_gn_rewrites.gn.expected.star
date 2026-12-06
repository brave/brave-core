# A condition rewritten, so set.
gn.condition("enable_desktop_android_extensions", set_condition = "is_android && enable_extensions_core")

# A condition extended, so `add_and`.
gn.condition("enable_service_discovery", add_and = "(!is_android || is_desktop_android)")

# A target declared with another call, so retyped.
gn.target(
    "common",
    # In one target, so scoped to it.
    re.match(re.pattern("\"b\\.cc\""), replace = "\"brave_b.cc\""),
    type = "source_set",
    retype = "component",
)

gn.template(
    "wrapper",
    gn.target(
        "target_name",
        # In a template's target, so scoped to both.
        re.match(re.pattern("\"run\\.py\""), replace = "\"brave_run.py\""),
    ),
)
