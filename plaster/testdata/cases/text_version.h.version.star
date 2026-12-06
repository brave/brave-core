text.region(
    "#if !BUILDFLAG(IS_ANDROID)",
    "#endif",
    # Make PRODUCT_VERSION available on Android: Brave's manifest version
    # has three parts, but version_info::GetVersionNumber wants four.
    text.line("#if !BUILDFLAG(IS_ANDROID)", remove = True),
    # Its closing directive goes with it.
    text.line("#endif", remove = True),
)
