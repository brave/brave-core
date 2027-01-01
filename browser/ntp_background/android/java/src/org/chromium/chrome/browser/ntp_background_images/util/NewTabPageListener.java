/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ntp_background_images.util;

import org.chromium.build.annotations.NullMarked;
import org.chromium.chrome.browser.ntp_background_images.model.TopSite;

import java.util.List;

@NullMarked
public interface NewTabPageListener {
    void updateInteractableFlag(boolean isFromBottomSheet);

    void updateNTPImage();

    void updateTopSites(List<TopSite> topSites);
}
