namespace features {

BASE_OVERRIDDEN_FEATURE(kShort, base::FEATURE_DISABLED_BY_DEFAULT);

BASE_OVERRIDDEN_FEATURE(kLong,
             "Long",
             base::FEATURE_DISABLED_BY_DEFAULT);

BASE_OVERRIDDEN_FEATURE(kLongerName, 
#if BUILDFLAG(IS_ANDROID)
  base::FEATURE_ENABLED_BY_DEFAULT
#else
  base::FEATURE_DISABLED_BY_DEFAULT
#endif
);

}  // namespace features
