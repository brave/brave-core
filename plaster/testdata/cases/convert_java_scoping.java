package org.chromium.chrome.browser.foo;

public class Outer {
    void draw() {
        paint(RED);
    }

    void update(int a) {
        refresh(a);
    }

    void update(long a) {
        refresh(a);
    }

    static class Inner {
        int mValue = 1;

        void go() {
            run(new Runnable() {
                @Override
                public void run() {
                    step();
                }
            });
        }
    }
}
