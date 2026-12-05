package org.chromium.chrome.browser.foo;

public class Activity {
    @Override
    public void onTabStateInitialized() {
        onTabStateInitialized_ChromiumImpl();
        onTabStateInitializedHandler();
    }

    private void onTabStateInitialized_ChromiumImpl() {
        upstream();
    }

    public boolean isLinkNavigationSupported(Activity activity) {
        if (!BraveMultiWindowUtils.shouldEnableMultiWindows()) return false;
        return isLinkNavigationSupportedChromiumImpl(activity);
    }

    public boolean isLinkNavigationSupportedChromiumImpl(Activity activity) {
        return true;
    }
}
