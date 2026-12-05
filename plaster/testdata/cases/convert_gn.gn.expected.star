# Depend on Brave's additions.
# And on Android.
# Brave's config, which set_defaults defines.
gn.target("browser",
    gn.condition("is_android", add = {"deps": "brave_android_deps"}),
    add = {"deps": "brave_deps"},
    extend = {"configs": "brave_config"},
)

gn.imports(add = ["//brave/browser/sources.gni"])
