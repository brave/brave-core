package org.chromium.chrome.browser.foo;

public class Foo {
    Foo(Context context) {
        super(context);
        mContext = context;
    }

    private Foo() {
        // Default.
        this(null);
    }

    @VisibleForTesting
    private boolean isEnabled(Profile profile) {
        // Upstream comment.
        return true;
    }

    void update(int value) {
        mValue = value;
    }

    void update(Map<String, Integer> values, final @Nullable Bundle state) {
        mValues = values;
    }

    void onStop() {}
}
