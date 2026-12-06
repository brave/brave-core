package org.chromium.chrome.browser.foo;

public class ContextMenuItem {
    @IntDef({
        Item.OPEN,
        Item.COPY,
        Item.COPY_CLEAN_LINK,
        Item.SHARE_CLEAN_LINK,
    })
    @Retention(RetentionPolicy.SOURCE)
    public @interface Item {
        int OPEN = 0;
        int COPY = 1;
        int COPY_CLEAN_LINK = 2;
        int SHARE_CLEAN_LINK = COPY_CLEAN_LINK + 1;
        // ALWAYS UPDATE!
        int NUM_ENTRIES = SHARE_CLEAN_LINK + 1;
    }

    @IntDef({ActionId.SHARE, ActionId.PRINT, ActionId.BRAVE_BOOKMARK, ActionId.BRAVE_SEARCH})
    public @interface ActionId {
        int SHARE = 0;
        int PRINT = 1;
        int BRAVE_BOOKMARK = 100;
        int BRAVE_SEARCH = BRAVE_BOOKMARK + 1;
    }

    @IntDef({Mode.LIGHT, Mode.DARK, Mode.SYSTEM, Mode.NUM_ENTRIES})
    public @interface Mode {
        int LIGHT = 0;
        int DARK = 1;
        int SYSTEM = 2;
        int NUM_ENTRIES = SYSTEM + 1;
    }
}
