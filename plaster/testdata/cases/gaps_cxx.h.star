cxx.type(
    "Foo",
    # Only desktop builds construct Foo.
    cxx.constructor(wrap = preprocessor_if("!BUILDFLAG(IS_ANDROID)")),
    # The chromium_src override defines Reload, calling upstream's.
    cxx.method("Reload", rename = "Reload_ChromiumImpl"),
    # Brave never reloads.
    cxx.method("CanReload", disable = True),
)
