# Record which profile Brave picks up on start.
cxx.function("GetLastUsedProfileDir", before_return = "brave::RecordLastUsedProfileDir();")

cxx.function(
    "RegisterSchemes",
    # Register Brave's scheme in place of chrome:// for WebUI.
    replace_token("kChromeUIScheme", "kBraveUIScheme"),
    # Register brave:// alongside the WebUI schemes.
    insert_after("// Register the WebUI schemes.", "url::AddStandardScheme(kBraveScheme, url::SCHEME_WITH_HOST);"),
    # Brave shows its own What's New, so the bubble takes Brave's delegate.
    cxx.call("ShowWhatsNewBubble", add_argument = "brave::WhatsNewDelegate()", argument_position = 0),
    # Brave logs nothing here.
    cxx.statement("LogSchemesRegistered();", disable = True),
)

# Renamed with every use in the file, as a chromium_src #define renames it.
cxx.function("InitializeProfile", rename = "InitializeProfile_ChromiumImpl")

cxx.function(
    "ShowProfile",
    # Only builds with extensions initialise them.
    cxx.statement("InitializeProfile(profile);", wrap = preprocessor_if("BUILDFLAG(ENABLE_EXTENSIONS)")),
)
