package org.chromium.chrome.browser.toolbar;

public class ToolbarManager {
    @VisibleForTesting
    void updateButtonVisibility() {
        mHomeButton.setVisibility(View.VISIBLE);
    }

    @IntRange(from = 0, to = 2) private int mVariant;

    @SuppressWarnings("unused")
    @Nullable
    private Tab mTab;
}
