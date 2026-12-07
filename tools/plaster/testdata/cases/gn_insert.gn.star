# Exercises gn.target("browser").
gn.target("browser", insert = {
    # Sorted among the labels; leaves `deps`, as gn edit moves it.
    "public_deps": "//brave/browser:core",
    # A one-line list gaining an item is written an item per line.
    "sources": "brave_browser.cc",
})

# Exercises gn.target("app").
gn.target("app", insert = {
    # No `deps`: a new assignment, where the style guide orders it.
    "deps": ["//brave/app:app", "//base"],
})
