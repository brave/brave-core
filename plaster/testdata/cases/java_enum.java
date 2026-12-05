package org.chromium.chrome.browser.foo;

public class Foo {
    enum Inline { A, B }

    public enum Page {
        MAIN(0),
        ADVANCED(1);

        private final int mId;

        Page(int id) {
            mId = id;
        }
    }

    enum Trailing {
        ONE,
        TWO,
    }
}
