/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_TABS_PUBLIC_PINNED_TAB_RESET_UTILS_H_
#define BRAVE_BROWSER_UI_TABS_PUBLIC_PINNED_TAB_RESET_UTILS_H_

#include <map>
#include <optional>
#include <string>

#include "url/gurl.h"

class BrowserWindowInterface;

namespace base {
class Value;
}  // namespace base

namespace content {
class WebContents;
}  // namespace content

namespace tabs {
class TabInterface;
}  // namespace tabs

namespace ui {
class MouseEvent;
}  // namespace ui

namespace pinned_tab_reset {

// The URL `contents` was pinned with, if it's a pinned tab that has one.
std::optional<GURL> GetPinnedUrl(const content::WebContents* contents);

// Keeps `contents` from ever getting a pinned URL. When `stands_in_for` is
// non-null, `contents` only stands in for it, like a shared pinned tab
// placeholder in an inactive window, and resetting `contents` resets
// `stands_in_for` instead. When `stands_in_for` is null, `contents` is simply
// excluded with no stand-in, e.g. the sidebar web panel's tab.
void ExcludeFromPinnedTabReset(content::WebContents* contents,
                               content::WebContents* stands_in_for);

// Writes `contents`'s pinned URL into `value`, a PinnedTabCodec entry for the
// startup pinned tabs pref, read back by MaybeDecodePinnedUrl(). No-op when
// there's none.
void MaybeEncodePinnedUrl(const content::WebContents* contents,
                          base::Value& value);

// Returns the pinned URL a PinnedTabCodec `value` was written with by
// MaybeEncodePinnedUrl(), when the pinned tab reset feature is on and the URL
// is present and usable.
std::optional<GURL> MaybeDecodePinnedUrl(const base::Value& value);

// Internal to pinned tab reset (IsUsablePinnedUrl() through
// ClearPinnedUrl()): used only by PinnedTabResetController to record, restore
// and clear a pinned tab's URL and to drive the close-tab shortcut. Not meant
// for use outside this component.

bool IsUsablePinnedUrl(const GURL& url);
bool IsExcluded(const content::WebContents* contents);

// True for contents that are excluded and don't stand in for any other
// contents, e.g. the sidebar web panel's tab. False for a shared pinned tab
// placeholder, which is also excluded but stands in for the real shared
// contents.
bool IsExcludedWithoutStandIn(const content::WebContents* contents);

// Returns the contents that hold the pinned URL for `contents`: itself, or for
// a placeholder, the contents it stands in for. Null when there's none.
content::WebContents* GetContentsWithPinnedUrl(content::WebContents* contents);

// True when `contents` already has a pinned URL recorded, or is waiting for
// its first commit to record one.
bool HasRecordedPinnedUrl(const content::WebContents* contents);

// Records `contents`'s pinned URL from its last committed URL, or waits for
// its first commit when it doesn't have one yet. No-op when excluded.
void RecordPinnedUrl(content::WebContents* contents);

// Sets `url` as the pinned URL of `contents`, replacing any existing one, and
// saves it to the session. No-op when excluded.
void SetPinnedUrl(content::WebContents* contents, const GURL& url);

// Forgets `contents`'s pinned URL and removes it from the session.
void ClearPinnedUrl(content::WebContents* contents);

// Hooks for the tab views, and the session and recently closed tab code. All
// are no-ops when the window has no PinnedTabResetController.

// Resets `tab` when `event` is a plain left double-click on a pinned tab.
void MaybeResetOnMousePressed(tabs::TabInterface* tab,
                              const ui::MouseEvent& event);
void MaybePopulateExtraData(BrowserWindowInterface& browser,
                            int index,
                            std::map<std::string, std::string>& extra_data);
void MaybeRestoreFromExtraData(
    BrowserWindowInterface* browser,
    content::WebContents* restored_contents,
    const std::map<std::string, std::string>& extra_data);

}  // namespace pinned_tab_reset

#endif  // BRAVE_BROWSER_UI_TABS_PUBLIC_PINNED_TAB_RESET_UTILS_H_
