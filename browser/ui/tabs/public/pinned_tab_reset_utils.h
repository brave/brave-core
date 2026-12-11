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

// The key the URL a tab was pinned with is stored under, in a PinnedTabCodec
// entry of the startup pinned tabs pref. Kept apart from upstream's "url", the
// last visited page, so turning the pinned tab reset feature off restores that
// instead. Distinct from kBravePinnedTabUrlKey, the SessionTab::extra_data key
// used for the close-tab/session-restore path.
inline constexpr char kBravePinnedUrl[] = "brave_pinned_url";

// Writes `contents`'s pinned URL into `value`, a PinnedTabCodec entry for the
// startup pinned tabs pref, read back by MaybeDecodePinnedUrl(). No-op when
// there's none.
void MaybeEncodePinnedUrl(const content::WebContents* contents,
                          base::Value& value);

// Returns the pinned URL a PinnedTabCodec `value` was written with by
// MaybeEncodePinnedUrl(), when the pinned tab reset feature is on and the URL
// is present and usable.
std::optional<GURL> MaybeDecodePinnedUrl(const base::Value& value);

// PinnedTabResetController and this component's own helpers use the rest of
// this header to record, query and clear a pinned tab's URL.

// True when `url` can be recorded as a pinned URL: valid, and not empty,
// about:blank or javascript:.
bool IsRecordableUrl(const GURL& url);

// True for contents that must never get a pinned URL: the sidebar web panel's,
// which carries a WebPanelMarker, and a shared pinned tab's dummy contents.
bool IsExcluded(const content::WebContents* contents);

// True for the dummy contents that stand in for a shared pinned tab's contents
// in the windows that don't hold them.
bool IsDummyContentsOfSharedContents(const content::WebContents* contents);

// Returns the contents that hold the pinned URL for `contents`: itself, or for
// dummy contents, the shared contents they stand in for. Null when there's
// none.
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

// Hooks for the tab views, and the startup, session and recently closed tab
// code. All are no-ops when the window has no PinnedTabResetController.

// Resets `tab` when `event` is a plain left double-click on an active pinned
// tab. Returns true when it did, so the tab view consumes the event.
bool MaybeResetOnMousePressed(tabs::TabInterface* tab,
                              const ui::MouseEvent& event);
void MaybePopulateExtraData(BrowserWindowInterface& browser,
                            int index,
                            std::map<std::string, std::string>& extra_data);
void MaybeRestoreFromExtraData(
    BrowserWindowInterface* browser,
    content::WebContents* restored_contents,
    const std::map<std::string, std::string>& extra_data);

// Records `url` as the pinned URL of `contents`, a pinned tab of `browser`,
// without waiting for a navigation to commit. Used for a pinned tab opened
// from the startup pinned tabs pref, whose first commit can be a redirect
// target or an error page.
void MaybeRestorePinnedUrl(BrowserWindowInterface* browser,
                           content::WebContents* contents,
                           const GURL& url);

}  // namespace pinned_tab_reset

#endif  // BRAVE_BROWSER_UI_TABS_PUBLIC_PINNED_TAB_RESET_UTILS_H_
