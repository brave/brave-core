// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_UI_VIEWS_OVERLAY_MAC_PIP_MAC_PIP_BEHAVIOR_H_
#define BRAVE_BROWSER_UI_VIEWS_OVERLAY_MAC_PIP_MAC_PIP_BEHAVIOR_H_

namespace views {
class Widget;
}

namespace mac_pip {
void Configure(views::Widget* widget, bool forced);
void SetOverlayVisible(views::Widget* widget, bool visible);
void SetForcedTucking(views::Widget* widget, bool forced);
void Detach(views::Widget* widget);

// True only while a native controller is attached and can accept a drag.
bool CanTuckForTesting(views::Widget* widget);
}  // namespace mac_pip
#endif  // BRAVE_BROWSER_UI_VIEWS_OVERLAY_MAC_PIP_MAC_PIP_BEHAVIOR_H_
