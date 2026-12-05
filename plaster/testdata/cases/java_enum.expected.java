package org.chromium.chrome.browser.foo;

public class Foo {
    enum Inline { A, B, BRAVE }

    public enum Page {
        MAIN(0),
        ADVANCED(1),
        BRAVE(2),
        SHIELDS(3);

        private final int mId;

        Page(int id) {
            mId = id;
            BraveFoo.onPage(id);
        }
    }

    enum Trailing {
        ONE,
        TWO,
        THREE,
    }
}
