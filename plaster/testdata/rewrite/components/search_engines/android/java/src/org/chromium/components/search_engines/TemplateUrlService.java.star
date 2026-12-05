java.type("TemplateUrlService", prepend = """/**
 * Returns whether the native service is available for JNI calls.
 *
 * The Java wrapper can outlive native teardown during activity
 * recreation. This does not indicate whether {@link #isLoaded()} returns true.
 */
public boolean hasNativeService() {
    return mNativeTemplateUrlServiceAndroid != 0;
}""")
