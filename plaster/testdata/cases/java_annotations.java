package org.chromium.chrome.browser.foo;

@NullMarked
public class Foo {
    private int mValue;

    @VisibleForTesting
    @Nullable
    String getName() {
        return null;
    }

    @Override
    public void run() {}
}
