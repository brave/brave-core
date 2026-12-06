# Depend on Brave's additions.
# Brave's config, which set_defaults defines.
gn.target(
    "browser",
    # And on Android.
    gn.condition("is_android", add = {"deps": "brave_android_deps"}),
    add = {"deps": "brave_deps"},
    extend = {"configs": "brave_config"},
)

# Depend on Brave's additions.
gn.imports(add = ["//brave/browser/sources.gni"])
