# Exercises java.imports().
java.imports(
    # Into existing groups, and as new groups where AOSP orders them.
    add = [
        "android.content.Intent",
        "androidx.annotation.Nullable",
        "androidx.annotation.IntDef",
        "org.chromium.chrome.browser.BraveFoo",
        "static org.chromium.build.NullUtil.assertNonNull",
        "javax.inject.Inject",
    ],
    remove = ["org.chromium.chrome.R", "java.util.List"],
)
