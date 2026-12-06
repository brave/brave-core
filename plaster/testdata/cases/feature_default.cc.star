# Exercises cxx.feature("kShort").
cxx.feature("kShort", set_default = "base::FEATURE_DISABLED_BY_DEFAULT")

# The arguments before the default keep their layout.
cxx.feature("kLong", set_default = "base::FEATURE_DISABLED_BY_DEFAULT")

# A per-platform default, written as the code it becomes.
cxx.feature("kLongerName", set_default = """
#if BUILDFLAG(IS_ANDROID)
  base::FEATURE_ENABLED_BY_DEFAULT
#else
  base::FEATURE_DISABLED_BY_DEFAULT
#endif
""")
