/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_SIDEBAR_SIDEBAR_CONTROLLER_H_
#define BRAVE_BROWSER_UI_SIDEBAR_SIDEBAR_CONTROLLER_H_

#include <memory>
#include <optional>
#include <string>

#include "base/memory/raw_ptr.h"
#include "base/scoped_observation.h"
#include "brave/components/sidebar/browser/sidebar_item.h"
#include "brave/components/sidebar/browser/sidebar_service.h"
#include "brave/components/sidebar/buildflags/buildflags.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "ui/base/mojom/window_open_disposition.mojom.h"
#include "ui/base/unowned_user_data/scoped_unowned_user_data.h"

static_assert(BUILDFLAG(ENABLE_SIDEBAR));

class BrowserWindowInterface;
class GURL;
class Profile;
class SidePanelUI;
class TabStripModel;
enum class SidePanelEntryId;

namespace content {
class WebContents;
}  // namespace content

namespace sidebar {

class Sidebar;
class SidebarModel;
class SidebarWebPanelController;

// This controls the sidebar. Each browser could have different runtime sidebar
// state and it's stored in the model. Model initializes with persisted data
// that stored in user data. That persisted data is per-profile data and
// SidebarService manages. That data will include installed sidebar item list,
// order and etc. Browser object will be the owner of this controller.
// This will observe SidebarService to know per-profile sidebar data changing
// such as adding new item or deleting existing item.
// Controller will request about add/delete items to SidebarService.
// TODO(https://github.com/brave/brave-browser/issues/45977): Avoid direct
// Browser dependency. We should pass what we need like TabStripModel.
class SidebarController : public SidebarService::Observer,
                          public TabStripModelObserver {
 public:
  DECLARE_USER_DATA(SidebarController);

  SidebarController(BrowserWindowInterface* browser, Profile* profile);
  ~SidebarController() override;

  // Returns the instance owned by `browser`, or nullptr. Null for windows that
  // cannot use the sidebar, such as popups and desktop PWAs.
  static SidebarController* From(BrowserWindowInterface* browser);

  SidebarController(const SidebarController&) = delete;
  SidebarController& operator=(const SidebarController&) = delete;

  // Called when the item at |index| is pressed by the user. Deactivates the
  // current panel if the item is already active.
  // |disposition| is only used for shortcut type items.
  void OnItemPressed(size_t index,
                     ui::mojom::WindowOpenDisposition disposition =
                         ui::mojom::WindowOpenDisposition::kCurrentTab);
  void AddItemWithCurrentTab();

  // Called by BraveSidePanelCoordinator when a side panel entry is shown or
  // hidden, so the sidebar can mirror which item is active.
  void HandleSidePanelOpened(SidePanelEntryId id);
  void HandleSidePanelClosed();

  // Called by BraveSidePanelCoordinator before showing an entry. True when a
  // surface the side panel is about to replace is already on screen, so the
  // open should not animate.
  bool ShouldSuppressSidePanelOpenAnimation() const;

  // Toggles a session-only "pin" that forces the sidebar control view
  // visible regardless of the current show option. Pinned state is cleared
  // when the show option changes (via OnShowSidebarOptionChanged) and when
  // the browser window closes; it is not persisted. V2 only — invoked by
  // the toolbar SidePanelButton when V2 is enabled.
  void ToggleSidebarPinning();
  bool sidebar_pinned() const { return sidebar_pinned_; }

  void SetSidePanelUIForTesting(SidePanelUI* side_panel_ui) {
    side_panel_ui_for_testing_ = side_panel_ui;
  }

  // If current browser doesn't have a tab for |url|, active tab will load
  // |url|. Otherwise, existing tab will be activated.
  // ShowSingletonTab() has similar functionality but it loads url in the
  // new tab.
  void LoadAtTab(const GURL& url);

  bool IsActiveIndex(std::optional<size_t> index) const;
  bool DoesBrowserHaveOpenedTabForItem(const SidebarItem& item) const;

  void TearDownPreBrowserWindowDestruction();

  // Synchronous and shutdown-only. No-op when no web panel is open. See
  // SidebarWebPanelController::CloseWebPanelForShutdown().
  void CloseWebPanelForShutdown();

  // True when `contents` is this window's open web panel.
  bool IsWebPanelTab(const content::WebContents* contents) const;

  void SetSidebar(Sidebar& sidebar);

  Sidebar* sidebar() const { return sidebar_; }
  SidebarModel* model() const { return sidebar_model_.get(); }

  SidebarWebPanelController* GetWebPanelController();
  SidebarService* GetSidebarService();

  // SidebarService::Observer overrides:
  void OnItemUpdated(const SidebarItem& item,
                     const SidebarItemUpdate& update) override;
  void OnShowSidebarOptionChanged(
      SidebarService::ShowSidebarOption option) override;

  // TabStripModelObserver overrides:
  void OnTabStripModelChanged(
      TabStripModel* tab_strip_model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override;

 private:
  void OnPreferenceChanged(const std::string& pref_name);

  SidePanelUI* GetSidePanelUI();

  // Pushes the web panel's open/closed state into the model's active index.
  void OnWebPanelStateChanged();

  // Iterate tabs by host (if tabs with host of URL exist).
  // Otherwise, load URL in the active tab.
  void IterateOrLoadAtActiveTab(const GURL& url);

  // Try to find a tab that loads |url| from other browsers
  // and activate it if found.
  bool ActiveTabFromOtherBrowsersForHost(const GURL& url);

  // Sidebar is visible when pinned regardless of show option.
  bool sidebar_pinned_ = false;
  raw_ptr<TabStripModel> tab_strip_model_ = nullptr;
  raw_ptr<Profile> profile_ = nullptr;
  raw_ptr<BrowserWindowInterface> browser_ = nullptr;
  raw_ptr<Sidebar> sidebar_ = nullptr;
  raw_ptr<SidePanelUI> side_panel_ui_for_testing_ = nullptr;

  std::unique_ptr<SidebarModel> sidebar_model_;
  std::unique_ptr<SidebarWebPanelController> web_panel_controller_;
  base::ScopedObservation<SidebarService, SidebarService::Observer>
      sidebar_service_observed_{this};
  ui::ScopedUnownedUserData<SidebarController> scoped_unowned_user_data_;
};

}  // namespace sidebar

#endif  // BRAVE_BROWSER_UI_SIDEBAR_SIDEBAR_CONTROLLER_H_
