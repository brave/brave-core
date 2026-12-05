json5.list("data",
    prepend = [
        # Declare the Brave-only Window Management runtime flag.
        #
        # Guards `Screen.isExtended`, `Screen.onchange`, `Window.getScreenDetails()`,
        # `ScreenDetails` and `ScreenDetailed`, which expose the multi-screen
        # layout.
        #
        # It has no `status`, so the generated `blink::features::kBraveWindowManagement`
        # is disabled by default and the flag stays off. The `brave://flags` entry
        # toggles that base::Feature, and `UpdateStatusFromBaseFeatures()` copies it
        # into the flag at renderer startup.
        """{
  name: "BraveWindowManagement",
}""",
        # Declare the Brave-only Global Privacy Control runtime flag.
        """{
  name: "BraveGlobalPrivacyControl",
  public: true,
  base_feature: "none",
}""",
    ],
)
