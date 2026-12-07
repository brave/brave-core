package org.chromium.chrome.browser.foo;

public class Activity {
    @Override
    public void onTabStateInitialized() {
        upstream();
    }

    public boolean isLinkNavigationSupported(Activity activity) {
        return true;
    }
}
