package org.chromium.chrome.browser.foo;

/** The foo. */
@NullMarked
final class Foo extends Base implements Runnable {
    private int mValue;

    static class Inner {
        void go() {}
    }

    @Override
    public void run() {}
}

class Bare {
    void go() {}
}
