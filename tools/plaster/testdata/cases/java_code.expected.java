package org.chromium.chrome.browser.foo;

public class Menu {
    static {
        BraveLibraryLoader.load();
        LibraryLoader.load();
    }

    void build(Group linkGroup) {
        linkGroup.add(createListItem(Item.COPY_LINK_ADDRESS));
        linkGroup.add(createListItem(Item.COPY_CLEAN_LINK));
        linkGroup.add(createListItem(Item.COPY_LINK_TEXT));
        boolean onlyHeader = false;
        if (controller == null || isChromeScheme()) {
            return;
        }
        if (isAddToHomeIntentSupported() && !isNativePage && (!isBraveNtp() || isDebug())) {
            BraveMenu.onShow();
            show();
        }
        BraveViewUtils.setVisibility(View.GONE, mView);
        BraveMenu.count();
        mHandler.post(
                () -> build(linkGroup));
    }
}
