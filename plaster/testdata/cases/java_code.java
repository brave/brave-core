package org.chromium.chrome.browser.foo;

public class Menu {
    static {
        LibraryLoader.load();
    }

    void build(Group linkGroup) {
        linkGroup.add(createListItem(Item.COPY_LINK_ADDRESS));
        linkGroup.add(createListItem(Item.COPY_LINK_TEXT));
        boolean onlyHeader = mGroup.getChildrenCount() == 1;
        if (controller == null) {
            return;
        }
        if (isAddToHomeIntentSupported() && !isNativePage) {
            show();
        }
        mView.setVisibility(View.GONE);
        mHandler.post(
                () -> build(linkGroup));
        Log.i(TAG, "built");
    }
}
