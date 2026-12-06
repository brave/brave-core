package org.chromium.chrome.browser;

public class Modes {
    enum Mode { LIGHT, DARK }

    int icon(Mode mode) {
        switch (mode) {
            case LIGHT:
                return R.drawable.light;
            case DARK:
                return R.drawable.dark;
        }
        return 0;
    }
}
