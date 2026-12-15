// SPDX-License-Identifier: BSD-3-Clause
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
