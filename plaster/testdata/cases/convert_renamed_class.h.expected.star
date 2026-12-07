# Rename the upstream class.
# Befriend the Brave subclass.
cxx.type(
    "Launcher",
    # Later entries name the class by its new name.
    cxx.method("OnFinished", make_virtual = True),
    # The first hook.
    # The second hook, which YAML places above the first.
    cxx.section(cxx.PROTECTED, prepend = snippet("""
        virtual void Second(
            int value) = 0;
        virtual void First() = 0;
    """)),
    rename = "Launcher_ChromiumImpl",
    friend = "class Launcher",
)
