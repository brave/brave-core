/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_SIDEBAR_SIDEBAR_UTILS_H_
#define BRAVE_BROWSER_UI_SIDEBAR_SIDEBAR_UTILS_H_

#include <optional>
#include <vector>

#include "base/containers/span.h"
#include "brave/components/sidebar/browser/sidebar_item.h"
#include "brave/components/sidebar/browser/sidebar_service.h"
#include "brave/components/sidebar/buildflags/buildflags.h"
#include "components/version_info/channel.h"
#include "ui/views/bubble/bubble_border.h"

static_assert(BUILDFLAG(ENABLE_SIDEBAR));

class BrowserWindowInterface;
class GURL;
class PrefService;
class Profile;
class SidebarWebPanelController;
class TabStripModel;
enum class SidePanelEntryId;

namespace gfx {
struct VectorIcon;
}  // namespace gfx

namespace content {
class WebContents;
}  // namespace content

namespace tabs {
class TabInterface;
}  // namespace tabs

namespace sidebar {

bool CanUseSidebar(BrowserWindowInterface* browser);
bool CanAddCurrentActiveTabToSidebar(BrowserWindowInterface* browser);
bool IsWebPanelFeatureEnabled();

// True if `focused_contents`'s focus event is web-panel-related: either its own
// contents area was clicked/focused, or focus is moving from the panel back
// to a normal tab.
bool IsWebPanelRelatedFocusChange(
    SidebarWebPanelController* web_panel_conteroller,
    TabStripModel* tab_strip_model,
    content::WebContents* focused_contents);

// Exported for testing.
bool HiddenDefaultSidebarItemsContains(SidebarService* service,
                                       const GURL& url);
GURL ConvertURLToBuiltInItemURL(const GURL& url);

// The sidebar strip icon for `type`. CHECKs for a type this build ships no
// catalog row for; callers only ask about items the provider offered them.
const gfx::VectorIcon& GetBuiltInItemIcon(SidebarItem::BuiltInItemType type);

SidePanelEntryId SidePanelIdFromSideBarItemType(
    SidebarItem::BuiltInItemType type);
SidePanelEntryId SidePanelIdFromSideBarItem(const SidebarItem& item);
std::optional<SidebarItem::BuiltInItemType> BuiltInItemTypeFromSidePanelId(
    SidePanelEntryId id);
void SetLastUsedSidePanel(PrefService* prefs,
                          std::optional<SidePanelEntryId> id);
std::optional<SidePanelEntryId> GetLastUsedSidePanel(
    BrowserWindowInterface* browser);

// Return the added item if item for |id| is added.
std::optional<SidebarItem> AddItemForSidePanelIdIfNeeded(Profile* profile,
                                                         SidePanelEntryId id);

// The panel item to open when the sidebar is opened without a specific target,
// or nullopt when `items` holds no panel item. Ranks the built-in panels by
// preference, which is a separate decision from the default display order in
// ProfileBuiltInItemProvider.
std::optional<SidebarItem> GetDefaultPanelItem(
    base::span<const SidebarItem> items);

SidebarService::ShowSidebarOption GetDefaultShowSidebarOption(
    version_info::Channel channel);

// Get bubble arrow direction based on sidebar position.
// Returns RIGHT_TOP if sidebar is on right.
views::BubbleBorder::Arrow GetBubbleArrowForSidebar(PrefService* prefs);

// Re-evaluates the sidebar's item highlight state for `browser`. Called when
// the active tab's URL changes, since a built-in sidebar item may track it.
void UpdateSidebarItemsState(BrowserWindowInterface* browser);

// CloseAllWebPanelsForShutdown() and MaybeCloseWebPanelForShutdown() both skip
// the page's unload handlers, so the panel's tab is gone before the caller's
// next statement and the page can't refuse. The shutdown paths need the
// synchrony: they snapshot the session on their next statement, and would
// otherwise persist the panel as an ordinary pinned tab.

// Closes the open web panel of every browser window, across all profiles.
// Called when quitting, before session services are shut down.
void CloseAllWebPanelsForShutdown();

// Closes `browser`'s web panel. No-op when `browser` has no sidebar controller
// or no open web panel. Called when a single window is closing, before the
// session and tab restore services snapshot it, and by the last-tab policy -
// the panel isn't one of the user's tabs, so it doesn't get to veto a gesture
// aimed at them. Despite the name the caller's close can still be refused
// afterwards, e.g. a window close blocked by an ongoing download.
void MaybeCloseWebPanelForShutdown(BrowserWindowInterface* browser);

// True when `contents` is `browser`'s open web panel. The panel is backed by a
// pinned tab, so pinned tab persistence has to skip it.
bool IsWebPanelTab(BrowserWindowInterface* browser,
                   const content::WebContents* contents);

// Same, for callers that hold a tab rather than a browser window.
bool IsWebPanelTab(tabs::TabInterface* tab);

// True when `browser`'s active tab is the open web panel. Split view creation
// uses the active tab as the pivot, so the panel must not be active for it.
bool IsWebPanelTabActive(BrowserWindowInterface* browser);

// True when the open web panel's tab is the only tab left. The panel is backed
// by a pinned tab but isn't one of the user's tabs, so such a strip is empty as
// far as the last-tab policy is concerned.
bool IsWebPanelOnlyTab(BrowserWindowInterface* browser);

}  // namespace sidebar

#endif  // BRAVE_BROWSER_UI_SIDEBAR_SIDEBAR_UTILS_H_
