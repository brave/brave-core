# Values are GN expressions, as written.
gn.variable("brave_sources", add = ['[ "b.cc" ]', '[ "c.cc" ]'], subtract = '[ "a.cc" ]')

# An import supplies `locales`, so values follow the last import.
gn.variable("locales", add = "brave_locales", imported = True)

# Exercises gn.target("browser").
gn.target(
    "browser",
    append = "if (is_win) {\n  sources += [ \"win.cc\" ]\n}",
)
