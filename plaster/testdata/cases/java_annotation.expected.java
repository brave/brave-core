package org.chromium.chrome.browser.toolbar;

public class ToolbarManager {
    void updateButtonVisibility() {
        mHomeButton.setVisibility(View.VISIBLE);
    }

    @IntRange(from = 0, to = 3) private int mVariant;

    @SuppressWarnings({"unused", "FieldCanBeLocal"})
    @Nullable
    private Tab mTab;
}
