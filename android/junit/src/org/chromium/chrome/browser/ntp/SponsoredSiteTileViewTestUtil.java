/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ntp;

import android.content.Context;
import android.view.View;
import android.widget.ImageView;
import android.widget.TextView;

import androidx.constraintlayout.widget.ConstraintLayout;

import org.chromium.base.ContextUtils;
import org.chromium.components.browser_ui.widget.R;
import org.chromium.components.browser_ui.widget.tile.TileView;

final class SponsoredSiteTileViewTestUtil {
    static final int TITLE_BOTTOM_PADDING = 7;

    private SponsoredSiteTileViewTestUtil() {}

    static TileView createTileView() {
        Context context = ContextUtils.getApplicationContext();
        InflatedTileView tileView = new InflatedTileView(context);

        ImageView iconView = new ImageView(context);
        iconView.setId(R.id.tile_view_icon);
        tileView.addView(iconView);

        View iconBackgroundView = new View(context);
        iconBackgroundView.setId(R.id.tile_view_icon_background);
        tileView.addView(iconBackgroundView);

        ImageView offlineBadgeView = new ImageView(context);
        offlineBadgeView.setId(R.id.offline_badge);
        tileView.addView(offlineBadgeView);

        ConstraintLayout textContainer = new ConstraintLayout(context);
        textContainer.setId(R.id.tile_text_container);
        ImageView pinnedShortcutBadgeView = new ImageView(context);
        pinnedShortcutBadgeView.setId(R.id.pinned_shortcut_badge);
        textContainer.addView(pinnedShortcutBadgeView);
        TextView titleView = new TextView(context);
        titleView.setId(R.id.tile_view_title);
        titleView.setPadding(0, 0, 0, TITLE_BOTTOM_PADDING);
        textContainer.addView(titleView);
        tileView.addView(textContainer);

        tileView.finishInflate();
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
