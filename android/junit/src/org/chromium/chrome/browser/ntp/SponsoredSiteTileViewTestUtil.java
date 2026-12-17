/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ntp;

import android.app.Activity;
import android.content.Context;
import android.view.LayoutInflater;
import android.widget.TextView;

import org.robolectric.Robolectric;

import org.chromium.components.browser_ui.test.BrowserUiTestFragmentActivity;
import org.chromium.components.browser_ui.widget.R;
import org.chromium.components.browser_ui.widget.tile.TileView;

final class SponsoredSiteTileViewTestUtil {
    static final int TITLE_BOTTOM_PADDING = 7;

    private SponsoredSiteTileViewTestUtil() {}

    static TileView createTileView() {
        Activity activity =
                Robolectric.buildActivity(BrowserUiTestFragmentActivity.class).setup().get();
        InflatedTileView tileView = new InflatedTileView(activity);
        LayoutInflater.from(activity).inflate(R.layout.tile_view_modern, tileView, true);
        tileView.finishInflate();

        TextView titleView = tileView.findViewById(R.id.tile_view_title);
        titleView.setPadding(
                titleView.getPaddingLeft(),
                titleView.getPaddingTop(),
                titleView.getPaddingRight(),
                TITLE_BOTTOM_PADDING);
        return tileView;
    }

    private static final class InflatedTileView extends TileView {
        InflatedTileView(Context context) {
            super(context, /* attrs= */ null);
        }

        void finishInflate() {
            onFinishInflate();
        }
    }
}
