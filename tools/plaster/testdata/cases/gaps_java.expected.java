package org.chromium.chrome.browser;

public class Modes {
    enum ModeChromium { LIGHT, DARK }

    int icon(ModeChromium mode) {
        switch (mode) {
            case LIGHT:
                return R.drawable.light;
        }
        return 0;
    }
}
