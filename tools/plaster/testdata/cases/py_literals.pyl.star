py.dict_key(
    "hooks",
    py.entry(
        "mac_toolchain",
        # The hook picked out by its name.
        py.dict_key("condition", set = "'False'"),
    ),
)

# After the key, its later lines at its indent.
py.dict_key("src/a", insert_after = ["'src/brave': {\n  'url': 'https://b',\n}"])
