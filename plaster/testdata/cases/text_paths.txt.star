# Unsafe buffers paths exclusions for Brave: vendored code Brave does not
# maintain.
text.file(append = snippet("""

    -brave/third_party/argon2/
    -brave/third_party/bip39wally-core-native/
"""))

# Brave's paths, ahead of upstream's by convention.
insert_before("-third_party/abseil-cpp/", "# Brave's are appended below.")
