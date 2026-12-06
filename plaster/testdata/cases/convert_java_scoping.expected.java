package org.chromium.chrome.browser.foo;

public class Outer {
    void draw() {
        paint(BRAVE);
    }

    void update(int a) {
        refreshBrave(a);
    }

    void update(long a) {
        refresh(a);
    }

    static class Inner {
        int mValue = 2;

        void go() {
            run(new Runnable() {
                @Override
                public void run() {
                    braveStep();
                }
            });
        }
    }
}
