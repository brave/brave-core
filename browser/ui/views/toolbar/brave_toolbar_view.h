/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_VIEWS_TOOLBAR_BRAVE_TOOLBAR_VIEW_H_
#define BRAVE_BROWSER_UI_VIEWS_TOOLBAR_BRAVE_TOOLBAR_VIEW_H_

#include <memory>
#include <vector>

#include "base/gtest_prod_util.h"
#include "base/memory/raw_ptr.h"
#include "base/scoped_observation.h"
#include "brave/components/ai_chat/core/common/buildflags/buildflags.h"
#include "brave/components/brave_vpn/common/buildflags/buildflags.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "components/prefs/pref_member.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/views/view_tracker.h"

#if BUILDFLAG(ENABLE_AI_CHAT)
class AIChatButton;
#endif

#if BUILDFLAG(ENABLE_BRAVE_VPN)
class BraveVPNButton;
#endif

class BraveBookmarkButton;
class BrowserWindowInterface;
class ScreenshotButton;
class SidePanelButton;
class TabStripComboButton;
class ToolbarButton;
class WalletButton;

namespace little_brave {
class LittleBraveProfileButton;
}  // namespace little_brave

class BraveToolbarView : public ToolbarView,
                         public ProfileAttributesStorage::Observer {
  METADATA_HEADER(BraveToolbarView, ToolbarView)
 public:
  class LayoutGuard;

  explicit BraveToolbarView(BrowserWindowInterface* browser,
                            BrowserView* browser_view);
  ~BraveToolbarView() override;

  BraveBookmarkButton* bookmark_button() const { return bookmark_; }
  WalletButton* wallet_button() const { return wallet_; }
  SidePanelButton* side_panel_button() const { return side_panel_; }
  ScreenshotButton* screenshot_button() const { return screenshot_button_; }
  ToolbarButton* vertical_tab_toggle_button() const {
    return vertical_tab_toggle_;
  }
  ToolbarButton* workspaces_button_for_testing() const {
    return workspaces_button_;
  }
  TabStripComboButton* combo_button() const { return combo_button_; }
  ToolbarButton* open_in_brave_button() const { return open_in_brave_button_; }
  little_brave::LittleBraveProfileButton* little_brave_profile_button() const {
    return little_brave_profile_button_;
  }
#if BUILDFLAG(ENABLE_AI_CHAT)
  AIChatButton* ai_chat_button() const { return ai_chat_button_; }
#endif

#if BUILDFLAG(ENABLE_BRAVE_VPN)
  BraveVPNButton* brave_vpn_button() const { return brave_vpn_; }
  bool IsBraveVPNButtonVisible() const;
  void OnVPNButtonVisibilityChanged();
#endif

  void UpdateHorizontalPadding();

  // Hides everything but the location bar while a Little Brave window is
  // collapsed to just its omnibox (see LittleBraveLauncher), and brings the
  // hidden views back when `collapsed` is false.
  void SetCollapsedToLocationBar(bool collapsed);

  void Init() override;
  void Layout(PassKey) override;
  void Update(content::WebContents* tab) override;
  void OnEditBookmarksEnabledChanged();
  void OnLocationBarIsWideChanged();
  void OnShowBookmarksButtonChanged();
  void OnShowScreenshotButtonChanged();
  void ShowBookmarkBubble(const GURL& url, bool already_bookmarked) override;
  void VisibilityChanged(views::View* starting_from, bool visible) override;
  void ChildVisibilityChanged(views::View* child) override;

 private:
  FRIEND_TEST_ALL_PREFIXES(BraveToolbarViewTest, ToolbarCornerRadiusTest);
  FRIEND_TEST_ALL_PREFIXES(BraveToolbarViewTest, ToolbarDividerNotShownTest);

  // Sets up the toolbar of a Little Brave window: the upstream normal toolbar
  // plus an "Open in Brave" button, without Brave's optional buttons.
  void InitForLittleBrave();

  void ResetLocationBarBounds();
  void ResetBookmarkButtonBounds();
  void UpdateBookmarkVisibility();
  void UpdateVerticalTabToggleVisibility();
  void UpdateVerticalTabTogglePlacement();
  void UpdateVerticalTabToggleState();
  void OnVerticalTabTogglePressed();
  void CreateWorkspaceButtonIfNeeded();
  void OnWorkspacesButtonPressed();
  void UpdateWorkspaceButtonVisibility();

  // Shows the name of the workspace this window has open beside the icon.
  // Unmanaged windows show the icon alone.
  void UpdateWorkspaceButtonLabel();
  void UpdateWorkspaceButtonPlacement();
  void OnCompactModePrefChanged();
  void UpdateComboButtonState();
  bool IsFocusModeOverlayActive() const;

  // ProfileAttributesStorage::Observer:
  void OnProfileAdded(const base::FilePath& profile_path) override;
  void OnProfileWasRemoved(const base::FilePath& profile_path,
                           const std::u16string& profile_name) override;

#if BUILDFLAG(ENABLE_AI_CHAT)
  void UpdateAIChatButtonVisibility();
#endif
  void UpdateWalletButtonVisibility();

  ToolbarDivider* toolbar_divider_for_testing() { return toolbar_divider_; }

  raw_ptr<TabStripComboButton> combo_button_ = nullptr;

  raw_ptr<ToolbarButton> vertical_tab_toggle_ = nullptr;
  raw_ptr<ToolbarButton> workspaces_button_ = nullptr;
  base::CallbackListSubscription workspaces_changed_subscription_;
  raw_ptr<BraveBookmarkButton> bookmark_ = nullptr;
  // Tracks the preference to determine whether bookmark editing is allowed.
  BooleanPrefMember edit_bookmarks_enabled_;

  raw_ptr<WalletButton> wallet_ = nullptr;
  raw_ptr<SidePanelButton> side_panel_ = nullptr;

#if BUILDFLAG(ENABLE_BRAVE_VPN)
  raw_ptr<BraveVPNButton> brave_vpn_ = nullptr;
  BooleanPrefMember show_brave_vpn_button_;
  BooleanPrefMember hide_brave_vpn_button_by_policy_;
#endif

  BooleanPrefMember show_bookmarks_button_;

#if BUILDFLAG(ENABLE_AI_CHAT)
  raw_ptr<AIChatButton> ai_chat_button_ = nullptr;
  BooleanPrefMember show_ai_chat_button_;
  BooleanPrefMember hide_ai_chat_button_by_policy_;
#endif

  raw_ptr<ScreenshotButton> screenshot_button_ = nullptr;
  raw_ptr<ToolbarButton> open_in_brave_button_ = nullptr;
  raw_ptr<little_brave::LittleBraveProfileButton> little_brave_profile_button_ =
      nullptr;
  BooleanPrefMember show_screenshot_button_;

  BooleanPrefMember show_wallet_button_;
  BooleanPrefMember wallet_disabled_by_policy_;
  BooleanPrefMember wallet_private_window_enabled_;

  BooleanPrefMember location_bar_is_wide_;
  BooleanPrefMember compact_horizontal_tabs_;

  BooleanPrefMember show_vertical_tabs_;
  BooleanPrefMember show_title_bar_on_vertical_tabs_;
  BooleanPrefMember vertical_tabs_collapsed_;
  BooleanPrefMember vertical_tabs_on_right_;
  BooleanPrefMember show_vertical_tab_toggle_button_;
#if BUILDFLAG(IS_LINUX)
  BooleanPrefMember use_custom_chrome_frame_;
#endif  // BUILDFLAG(IS_LINUX)

  // The views hidden by SetCollapsedToLocationBar().
  std::vector<std::unique_ptr<views::ViewTracker>> hidden_while_collapsed_;
  bool collapsed_to_location_bar_ = false;

  // Whether this toolbar has been initialized.
  bool brave_initialized_ = false;
  // Tracks profile count to determine whether profile switcher should be shown.
  base::ScopedObservation<ProfileAttributesStorage,
                          ProfileAttributesStorage::Observer>
      profile_observer_{this};
};

#endif  // BRAVE_BROWSER_UI_VIEWS_TOOLBAR_BRAVE_TOOLBAR_VIEW_H_
