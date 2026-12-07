package org.chromium.chrome.browser.foo;

public class MediaSessionHelper {
    void observe() {
        mObserver = new WebContentsObserver(mWebContents) {
            @Override
            public void didFinishNavigationInPrimaryMainFrame(NavigationHandle navigation) {
                update();
            }
        };
        mOther = new WebContentsObserver(mOther) {
            @Override
            public void didFinishNavigationInPrimaryMainFrame(NavigationHandle navigation) {}
        };
    }
}
