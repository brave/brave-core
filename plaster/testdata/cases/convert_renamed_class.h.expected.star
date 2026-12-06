# Rename the upstream class.
# Befriend the Brave subclass.
cxx.type(
    "Launcher",
    # Later entries name the class by its new name.
    cxx.method("OnFinished", make_virtual = True),
    # The first hook.
    # The second hook, which YAML places above the first.
    cxx.section("protected", prepend = "virtual void Second(\n    int value) = 0;\nvirtual void First() = 0;"),
    rename = "Launcher_ChromiumImpl",
    friend = "class Launcher",
)
