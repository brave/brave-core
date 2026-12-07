py.assignment(
    "CHANNELS",
    # Brave ships no canary channel.
    py.dict_key("canary", remove()),
)

# Brave uploads its symbols elsewhere.
py.function("upload_symbols", disable())
