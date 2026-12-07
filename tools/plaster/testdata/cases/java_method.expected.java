package org.chromium.chrome.browser.foo;

public class Foo {
    Foo(Context context) {
        super(context);
        BraveFoo.init(context);
        mContext = context;
    }

    Foo() {
        // Default.
        this(null);
    }

    @VisibleForTesting
    protected boolean isEnabled(Profile profile) {
        if (BraveFoo.isDisabled(profile)) return false;
        // Upstream comment.
        return true;
    }

    void update(int value) {
        mValue = value;
        BraveFoo.onUpdate(value);
    }

    synchronized void update(Map<String, Integer> values, final @Nullable Bundle state) {
        mValues = values;
    }

    void onStop() {
        BraveFoo.onStop();
    }
}
