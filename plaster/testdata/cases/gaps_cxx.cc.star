# Brave has no Chrome Labs.
cxx.feature("kChromeLabs", remove())

# Brave's override defines its own helpers.
cxx.namespace("internal", remove())

# Brave's Foo holds more.
cxx.static_assert("sizeof(Foo) == 16", remove())

cxx.function(
    "Name",
    # Brave names every mode itself.
    cxx.switch("mode", disable()),
)
