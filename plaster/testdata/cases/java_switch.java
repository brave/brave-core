package org.chromium.chrome.browser.foo;

public class Strings {
    int name(@Type int type) {
        switch (type) {
            case Type.A:
            case Type.B:
                return R.string.a;
            default:
                return 0;
        }
    }

    int icon(@Type int type) {
        return switch (type) {
            case Type.A -> R.drawable.a;
            case Type.B -> R.drawable.b;
        };
    }
}
