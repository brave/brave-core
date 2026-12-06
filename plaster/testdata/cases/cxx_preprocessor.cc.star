# Brave's actions, ahead of upstream's.
cxx.macro_list("TOOLBAR_ACTION_IDS", prepend = ["E(kActionShowBrave)"], append = "E(kActionShowShields)")

# Desktop Android extensions are Android with extensions.
cxx.pp_if(
    "BUILDFLAG(ENABLE_DESKTOP_ANDROID_EXTENSIONS)",
    set_condition = "BUILDFLAG(IS_ANDROID) && BUILDFLAG(ENABLE_EXTENSIONS_CORE)",
    expect = 2,
)

# Linux too, across the continued line.
cxx.pp_if("BUILDFLAG(IS_WIN) || BUILDFLAG(IS_MAC)", add_or = "BUILDFLAG(IS_LINUX)")
cxx.pp_if(
    "BUILDFLAG(IS_ANDROID)",
    # Only Android's definition.
    cxx.feature("kFoo", set_default = "base::FEATURE_DISABLED_BY_DEFAULT"),
)

# Brave's AI Chat type.
cxx.static_assert("syncer::GetNumDataTypes()", adjust = 1)

# Brave's property.
cxx.metadata("Button", append = "ADD_PROPERTY_METADATA(bool, BraveMode)")
