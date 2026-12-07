package org.chromium.chrome.browser.toolbar;

public class ToolbarManager {
    private boolean mShowHomeButton;

    boolean isHomeButtonEnabled() {
        if (mShowHomeButton) {
            return true;
        }
        return HomepageManager.isHomepageEnabled();
    }

    void recordToolbarShown() {
        RecordUserAction.record("MobileToolbarShown");
        mTracker.notifyEvent(EventConstants.TOOLBAR_SHOWN, mProfile);
    }

    @Deprecated
    void showLegacyToolbar() {
        mLegacyToolbar.show();
    }
}
