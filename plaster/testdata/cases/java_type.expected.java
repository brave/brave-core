package org.chromium.chrome.browser.foo;

/** The foo. */
@NullMarked
public class Foo extends BraveBase implements Runnable, Closeable, AutoCloseable {
    private boolean mBraveFlag;

    private int mValue;

    static final class Inner {
        void go() {}
    }

    @Override
    public void run() {}

    void braveExtra() {}
}

abstract class Bare extends BraveBare implements Runnable {
    void go() {}
}
