package org.chromium.chrome.browser.toolbar;

public class ToolbarManager {
    private boolean mShowBraveHomeButton;

    boolean isHomeButtonEnabled() {
        if (mShowBraveHomeButton) {
            BraveToolbarMetrics.recordHomeButtonQuery();
            return true;
        }
        BraveToolbarMetrics.recordHomeButtonQuery();
        return HomepageManager.isHomepageEnabled();
    }

    void recordToolbarShown() {
        // RecordUserAction.record("MobileToolbarShown");
        mTracker.notifyEvent(mActivity, EventConstants.TOOLBAR_SHOWN, mProfile);
    }

}
