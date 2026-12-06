package org.chromium.chrome.browser.foo;

public class ContextMenuItem {
    @IntDef({
        Item.OPEN,
        Item.COPY,
    })
    @Retention(RetentionPolicy.SOURCE)
    public @interface Item {
        int OPEN = 0;
        int COPY = 1;
        // ALWAYS UPDATE!
        int NUM_ENTRIES = 2;
    }

    @IntDef({ActionId.SHARE, ActionId.PRINT})
    public @interface ActionId {
        int SHARE = 0;
        int PRINT = 1;
    }

    @IntDef({Mode.LIGHT, Mode.DARK, Mode.NUM_ENTRIES})
    public @interface Mode {
        int LIGHT = 0;
        int DARK = 1;
        int NUM_ENTRIES = 2;
    }
}
