namespace features {

BASE_OVERRIDDEN_FEATURE(kShort, base::FEATURE_DISABLED_BY_DEFAULT);

BASE_FEATURE(kLong,
             "Long",
             base::FEATURE_ENABLED_BY_DEFAULT);

BASE_FEATURE(kLongerName, base::FEATURE_ENABLED_BY_DEFAULT);

}  // namespace features
