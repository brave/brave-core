package org.chromium.chrome.browser.foo;

public class Strings {
    int name(@Type int type) {
        switch (type) {
            case Type.BRAVE:
            case Type.SHIELDS:
                return R.string.brave;
            case Type.A:
            case Type.BRAVE_A:
            case Type.B:
                BraveStrings.record(type);
                return R.string.a;
            default:
                return 0;
        }
    }

    int icon(@Type int type) {
        return switch (type) {
            case Type.BRAVE -> R.drawable.brave;
            case Type.SHIELDS -> {
                int id = R.drawable.shields;
                yield id;
            }
            case Type.A -> R.drawable.a;
            case Type.B, Type.BRAVE_B -> R.drawable.b;
        };
    }
}
