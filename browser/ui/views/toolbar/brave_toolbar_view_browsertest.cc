// Copyright (c) 2019 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ui/views/toolbar/brave_toolbar_view.h"

#include "base/check.h"
#include "base/command_line.h"
#include "base/functional/callback_helpers.h"
#include "base/i18n/base_i18n_switches.h"
#include "base/i18n/rtl.h"
#include "base/location.h"
#include "base/memory/raw_ptr.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "brave/browser/night_mode/pref_names.h"
#include "brave/browser/ui/night_mode/night_mode_button.h"
#include "brave/browser/ui/tabs/brave_split_tab_menu_model.h"
#include "brave/browser/ui/tabs/brave_tab_prefs.h"
#include "brave/browser/ui/views/frame/brave_browser_view.h"
#include "brave/browser/ui/views/location_bar/brave_location_bar_view.h"
#include "brave/browser/ui/views/tabs/vertical_tab_utils.h"
#include "brave/browser/ui/views/toolbar/bookmark_button.h"
#include "brave/browser/ui/views/toolbar/screenshot_button.h"
#include "brave/browser/ui/views/toolbar/side_panel_button.h"
#include "brave/browser/workspaces/features.h"
#include "brave/components/ai_chat/core/common/buildflags/buildflags.h"
#include "brave/components/brave_vpn/common/buildflags/buildflags.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/constants/pref_names.h"
#include "brave/components/constants/webui_url_constants.h"
#include "brave/components/skus/common/features.h"
#include "brave/components/tor/buildflags/buildflags.h"
#include "brave/grit/brave_generated_resources.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/profiles/profile_test_util.h"
#include "chrome/browser/profiles/profile_window.h"
#include "chrome/browser/search_engines/template_url_service_factory.h"
#include "chrome/browser/themes/theme_service.h"
#include "chrome/browser/themes/theme_service_factory.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window/public/browser_window_features.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/layout_constants.h"
#include "chrome/browser/ui/side_panel/side_panel_entry.h"
#include "chrome/browser/ui/side_panel/side_panel_entry_id.h"
#include "chrome/browser/ui/side_panel/side_panel_entry_key.h"
#include "chrome/browser/ui/tabs/split_tab_menu_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/custom_corners_background.h"
#include "chrome/browser/ui/views/frame/toolbar_button_provider.h"
#include "chrome/browser/ui/views/profiles/avatar_toolbar_button.h"
#include "chrome/browser/ui/views/side_panel/side_panel.h"
#include "chrome/browser/ui/views/side_panel/side_panel_coordinator.h"
#include "chrome/browser/ui/views/toolbar/browser_app_menu_button.h"
#include "chrome/browser/ui/views/toolbar/split_tabs_button.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "chrome/common/pref_names.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/search_test_utils.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/grit/brave_components_strings.h"
#include "components/policy/core/browser/browser_policy_connector.h"
#include "components/policy/core/common/mock_configuration_policy_provider.h"
#include "components/policy/core/common/policy_map.h"
#include "components/policy/policy_constants.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/test_utils.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/mojom/window_open_disposition.mojom.h"
#include "ui/events/event.h"
#include "ui/native_theme/mock_os_settings_provider.h"
#include "ui/native_theme/native_theme.h"
#include "ui/views/test/button_test_api.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
#include "brave/browser/ui/views/toolbar/wallet_button.h"
#include "brave/components/brave_wallet/browser/pref_names.h"
#endif

#if BUILDFLAG(ENABLE_AI_CHAT)
#include "brave/browser/ui/side_panel/ai_chat/ai_chat_side_panel_utils.h"
#include "brave/browser/ui/views/toolbar/ai_chat_button.h"
#include "brave/components/ai_chat/core/browser/utils.h"
#include "brave/components/ai_chat/core/common/features.h"
#include "brave/components/ai_chat/core/common/pref_names.h"
#include "ui/views/animation/ink_drop.h"
#include "ui/views/animation/ink_drop_state.h"
#endif

#if BUILDFLAG(ENABLE_TOR)
#include "brave/browser/tor/tor_profile_manager.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_VPN)
#include "brave/browser/ui/brave_vpn/brave_vpn_controller.h"
#include "brave/browser/ui/views/toolbar/brave_vpn_button.h"
#include "brave/components/brave_vpn/common/brave_vpn_utils.h"
#include "brave/components/brave_vpn/common/features.h"
#include "brave/components/brave_vpn/common/pref_names.h"
#endif

class BraveToolbarViewTest : public InProcessBrowserTest {
 public:
  BraveToolbarViewTest() = default;
  BraveToolbarViewTest(const BraveToolbarViewTest&) = delete;
  BraveToolbarViewTest& operator=(const BraveToolbarViewTest&) = delete;
  ~BraveToolbarViewTest() override = default;

  // InProcessBrowserTest override
  void SetUpOnMainThread() override { Init(browser()); }

  void SetUpInProcessBrowserTestFixture() override {
    InProcessBrowserTest::SetUpInProcessBrowserTestFixture();
    provider_.SetDefaultReturns(
        /*is_initialization_complete_return=*/true,
        /*is_first_policy_load_complete_return=*/true);
    policy::BrowserPolicyConnector::SetPolicyProviderForTesting(&provider_);
  }

#if BUILDFLAG(ENABLE_BRAVE_VPN)
  void BlockVPNByPolicy(bool value) {
    policy::PolicyMap policies;
    policies.Set(policy::key::kBraveVPNDisabled, policy::POLICY_LEVEL_MANDATORY,
                 policy::POLICY_SCOPE_MACHINE, policy::POLICY_SOURCE_PLATFORM,
                 base::Value(value), nullptr);
    provider_.UpdateChromePolicy(policies);
    EXPECT_EQ(brave_vpn::IsBraveVPNDisabledByPolicy(
                  browser()->GetProfile()->GetPrefs()),
              value);
  }
#endif

#if BUILDFLAG(ENABLE_AI_CHAT)
  void BlockAIChatByPolicy(bool value) {
    policy::PolicyMap policies;
    policies.Set(policy::key::kBraveAIChatEnabled,
                 policy::POLICY_LEVEL_MANDATORY, policy::POLICY_SCOPE_MACHINE,
                 policy::POLICY_SOURCE_PLATFORM, base::Value(!value), nullptr);
    provider_.UpdateChromePolicy(policies);
    EXPECT_EQ(ai_chat::IsAIChatEnabled(browser()->GetProfile()->GetPrefs()),
              !value);
  }
#endif

  void Init(BrowserWindowInterface* browser) {
    BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser);
    ASSERT_NE(browser_view, nullptr);

    toolbar_view_ = static_cast<BraveToolbarView*>(browser_view->toolbar());
    ASSERT_NE(toolbar_view_, nullptr);

    toolbar_button_provider_ = browser_view->toolbar_button_provider();
    ASSERT_NE(toolbar_button_provider_, nullptr);
  }

 protected:
  bool is_avatar_button_shown() {
    auto* button = static_cast<AvatarToolbarButton*>(
        toolbar_button_provider_->GetAvatarToolbarButtonInterface());
    DCHECK(button);
    return button->GetVisible();
  }

  bool is_bookmark_button_shown() {
    BraveBookmarkButton* bookmark_button = toolbar_view_->bookmark_button();
    DCHECK(bookmark_button);
    return bookmark_button->GetVisible();
  }

  ScreenshotButton* screenshot_button() {
    return toolbar_view_->screenshot_button();
  }

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
  bool is_wallet_button_shown(BrowserWindowInterface* browser) {
    BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser);
    toolbar_view_ = static_cast<BraveToolbarView*>(browser_view->toolbar());
    WalletButton* wallet_button = toolbar_view_->wallet_button();
    return wallet_button->GetVisible();
  }
#endif

#if BUILDFLAG(ENABLE_AI_CHAT)
  bool is_ai_chat_button_shown(BrowserWindowInterface* browser) {
    BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser);
    toolbar_view_ = static_cast<BraveToolbarView*>(browser_view->toolbar());
    AIChatButton* button = toolbar_view_->ai_chat_button();
    if (!button) {
      return false;
    }
    return button->GetVisible();
  }
#endif

  AvatarToolbarButton* GetAvatarToolbarButton(BrowserWindowInterface* browser) {
    return static_cast<AvatarToolbarButton*>(
        BrowserView::GetBrowserViewForBrowser(browser)
            ->toolbar_button_provider()
            ->GetAvatarToolbarButtonInterface());
  }

  raw_ptr<ToolbarButtonProvider, DanglingUntriaged> toolbar_button_provider_ =
      nullptr;
  raw_ptr<BraveToolbarView, DanglingUntriaged> toolbar_view_ = nullptr;
  testing::NiceMock<policy::MockConfigurationPolicyProvider> provider_;
};

#if BUILDFLAG(ENABLE_BRAVE_VPN)
class BraveToolbarViewTest_VPNEnabled : public BraveToolbarViewTest {
 public:
  BraveToolbarViewTest_VPNEnabled() {
    scoped_feature_list_.InitWithFeatures(
        {
            skus::features::kSkusFeature,
            brave_vpn::features::kBraveVPN,
        },
        {});
  }

 protected:
  base::test::ScopedFeatureList scoped_feature_list_;
};
#endif

#if BUILDFLAG(ENABLE_AI_CHAT)
class BraveToolbarViewTest_AIChatEnabled : public BraveToolbarViewTest {
 public:
  BraveToolbarViewTest_AIChatEnabled() {
    scoped_feature_list_.InitWithFeatures({ai_chat::features::kAIChat}, {});
  }

 protected:
  base::test::ScopedFeatureList scoped_feature_list_;
};

class BraveToolbarViewTest_AIChatDisabled : public BraveToolbarViewTest {
 public:
  BraveToolbarViewTest_AIChatDisabled() {
    scoped_feature_list_.InitWithFeatures({}, {ai_chat::features::kAIChat});
  }

 protected:
  base::test::ScopedFeatureList scoped_feature_list_;
};
#endif

#if BUILDFLAG(ENABLE_BRAVE_VPN)
IN_PROC_BROWSER_TEST_F(BraveToolbarViewTest_VPNEnabled, VPNButtonVisibility) {
  auto* browser_view = BraveBrowserView::GetBrowserViewForBrowser(browser());
  auto* toolbar = static_cast<BraveToolbarView*>(browser_view->toolbar());
  auto* prefs = browser()->GetProfile()->GetPrefs();

  // Button is visible by default.
  EXPECT_TRUE(prefs->GetBoolean(brave_vpn::prefs::kBraveVPNShowButton));
  EXPECT_TRUE(toolbar->brave_vpn_button()->GetVisible());
  EXPECT_EQ(BraveVPNController::From(browser())->GetAnchorViewForTesting(),
            toolbar->brave_vpn_button());

  // Hide button.
  prefs->SetBoolean(brave_vpn::prefs::kBraveVPNShowButton, false);
  EXPECT_FALSE(toolbar->brave_vpn_button()->GetVisible());
  EXPECT_EQ(BraveVPNController::From(browser())->GetAnchorViewForTesting(),
            static_cast<views::View*>(toolbar->app_menu_button()));
  // Show button.
  prefs->SetBoolean(brave_vpn::prefs::kBraveVPNShowButton, true);
  EXPECT_TRUE(toolbar->brave_vpn_button()->GetVisible());
  BlockVPNByPolicy(true);
  EXPECT_FALSE(toolbar->brave_vpn_button()->GetVisible());
  EXPECT_TRUE(prefs->GetBoolean(brave_vpn::prefs::kBraveVPNShowButton));
  BlockVPNByPolicy(false);
  EXPECT_TRUE(toolbar->brave_vpn_button()->GetVisible());
  EXPECT_TRUE(prefs->GetBoolean(brave_vpn::prefs::kBraveVPNShowButton));
}
#endif

#if BUILDFLAG(ENABLE_AI_CHAT)
IN_PROC_BROWSER_TEST_F(BraveToolbarViewTest_AIChatEnabled,
                       AIChatButtonOpenTargetTest) {
  auto* prefs = browser()->GetProfile()->GetPrefs();

  // Load in sidebar is default.
  EXPECT_FALSE(prefs->GetBoolean(
      ai_chat::prefs::kBraveAIChatToolbarButtonOpensFullPage));

  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser());
  auto* toolbar_view_ = static_cast<BraveToolbarView*>(browser_view->toolbar());
  AIChatButton* button = toolbar_view_->ai_chat_button();
  auto* menu_model = static_cast<ui::SimpleMenuModel*>(button->menu_model());
  auto open_in_full_page_cmd_index =
      menu_model->GetIndexOfCommandId(AIChatButton::kOpenInFullPage);
  auto open_in_sidebar_cmd_index =
      menu_model->GetIndexOfCommandId(AIChatButton::kOpenInSidebar);
  ASSERT_TRUE(open_in_full_page_cmd_index.has_value());
  ASSERT_TRUE(open_in_sidebar_cmd_index.has_value());
  EXPECT_FALSE(
      menu_model->IsItemCheckedAt(open_in_full_page_cmd_index.value()));
  EXPECT_TRUE(menu_model->IsItemCheckedAt(open_in_sidebar_cmd_index.value()));

  // Check loaded in sidebar.
  SidePanelEntryKey ai_chat_key =
      SidePanelEntry::Key(SidePanelEntryId::kChatUI);
  auto* side_panel_coordinator = SidePanelCoordinator::From(browser());
  EXPECT_FALSE(side_panel_coordinator->IsSidePanelShowing());
  button->ButtonPressed();
  EXPECT_TRUE(side_panel_coordinator->IsSidePanelEntryShowing(ai_chat_key));

  // Check loaded in full page.
  prefs->SetBoolean(ai_chat::prefs::kBraveAIChatToolbarButtonOpensFullPage,
                    true);
  EXPECT_TRUE(menu_model->IsItemCheckedAt(open_in_full_page_cmd_index.value()));
  EXPECT_FALSE(menu_model->IsItemCheckedAt(open_in_sidebar_cmd_index.value()));
  auto* tab_strip_model = browser()->tab_strip_model();
  button->ButtonPressed();
  auto* web_contents = tab_strip_model->GetActiveWebContents();
  EXPECT_EQ(GURL(kAIChatUIURL), web_contents->GetVisibleURL());
}

IN_PROC_BROWSER_TEST_F(BraveToolbarViewTest_AIChatEnabled,
                       AIChatButtonHighlightFollowsSidebar) {
  auto* prefs = browser()->GetProfile()->GetPrefs();
  ASSERT_FALSE(prefs->GetBoolean(
      ai_chat::prefs::kBraveAIChatToolbarButtonOpensFullPage));

  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser());
  auto* toolbar_view_ = static_cast<BraveToolbarView*>(browser_view->toolbar());
  AIChatButton* button = toolbar_view_->ai_chat_button();
  ASSERT_TRUE(button);

  auto* ink_drop = views::InkDrop::Get(button)->GetInkDrop();
  auto is_highlighted = [&]() {
    return ink_drop->GetTargetInkDropState() == views::InkDropState::ACTIVATED;
  };

  SidePanelEntryKey ai_chat_key =
      SidePanelEntry::Key(SidePanelEntryId::kChatUI);
  SidePanelEntryKey bookmarks_key =
      SidePanelEntry::Key(SidePanelEntryId::kBookmarks);
  auto* side_panel_coordinator = SidePanelCoordinator::From(browser());
  // Show() waits for panel contents to load; skip that delay and animations so
  // entry switches are observable without racing WaitForEntry.
  side_panel_coordinator->SetNoDelaysForTesting(true);
  side_panel_coordinator->DisableAnimationsForTesting();
  ASSERT_FALSE(side_panel_coordinator->IsSidePanelShowing());
  EXPECT_FALSE(is_highlighted());

  auto wait_for_entry = [&](const SidePanelEntryKey& key, bool showing,
                            const base::Location& loc = FROM_HERE) {
    SCOPED_TRACE(loc.ToString());
    ASSERT_TRUE(base::test::RunUntil([&]() {
      return side_panel_coordinator->IsSidePanelEntryShowing(key) == showing;
    }));
  };

  button->ButtonPressed();
  wait_for_entry(ai_chat_key, true);
  EXPECT_TRUE(is_highlighted());

  // Switching to another sidebar panel should clear the highlight.
  side_panel_coordinator->Show(bookmarks_key);
  wait_for_entry(bookmarks_key, true);
  EXPECT_FALSE(side_panel_coordinator->IsSidePanelEntryShowing(ai_chat_key));
  EXPECT_FALSE(is_highlighted());

  button->ButtonPressed();
  wait_for_entry(ai_chat_key, true);
  EXPECT_TRUE(is_highlighted());

  button->ButtonPressed();
  wait_for_entry(ai_chat_key, false);
  EXPECT_FALSE(is_highlighted());

  // Opening Leo from the side panel (not the toolbar button) should still
  // highlight the button.
  side_panel_coordinator->Show(ai_chat_key);
  wait_for_entry(ai_chat_key, true);
  EXPECT_TRUE(is_highlighted());

  // The toolbar open-target pref is only consulted on click. Changing it does
  // not open, close, or convert the current Leo panel, so highlight stays.
  prefs->SetBoolean(ai_chat::prefs::kBraveAIChatToolbarButtonOpensFullPage,
                    true);
  EXPECT_TRUE(side_panel_coordinator->IsSidePanelEntryShowing(ai_chat_key));
  EXPECT_TRUE(is_highlighted());

  // OpenConversationFullPage() moves the live panel into a tab and closes it.
  content::WebContents* panel_contents = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&]() {
    panel_contents = ai_chat::GetSidePanelWebContents(browser());
    return panel_contents != nullptr;
  }));
  ASSERT_TRUE(ai_chat::MaybeMoveSidePanelChatToTab(panel_contents));
  wait_for_entry(ai_chat_key, false);
  EXPECT_FALSE(is_highlighted());

  // Full-page mode should not highlight when the toolbar button is pressed.
  button->ButtonPressed();
  EXPECT_EQ(
      GURL(kAIChatUIURL),
      browser()->tab_strip_model()->GetActiveWebContents()->GetVisibleURL());
  EXPECT_FALSE(is_highlighted());
}

IN_PROC_BROWSER_TEST_F(BraveToolbarViewTest_AIChatEnabled,
                       AIChatButtonVisibility) {
  auto* prefs = browser()->GetProfile()->GetPrefs();

  // Button is visible by default.
  EXPECT_TRUE(prefs->GetBoolean(ai_chat::prefs::kBraveAIChatShowToolbarButton));
  EXPECT_TRUE(is_ai_chat_button_shown(browser()));

  // Hide button.
  prefs->SetBoolean(ai_chat::prefs::kBraveAIChatShowToolbarButton, false);
  EXPECT_FALSE(is_ai_chat_button_shown(browser()));

  // Show button.
  prefs->SetBoolean(ai_chat::prefs::kBraveAIChatShowToolbarButton, true);
  EXPECT_TRUE(is_ai_chat_button_shown(browser()));
  BlockAIChatByPolicy(true);
  EXPECT_TRUE(prefs->GetBoolean(ai_chat::prefs::kBraveAIChatShowToolbarButton));
  EXPECT_FALSE(is_ai_chat_button_shown(browser()));
  BlockAIChatByPolicy(false);
  EXPECT_TRUE(prefs->GetBoolean(ai_chat::prefs::kBraveAIChatShowToolbarButton));
  EXPECT_TRUE(is_ai_chat_button_shown(browser()));
}

IN_PROC_BROWSER_TEST_F(BraveToolbarViewTest_AIChatEnabled,
                       AIChatButtonVisibility_PrivateProfile) {
  auto* incognito_browser = CreateIncognitoBrowser(browser()->GetProfile());
  EXPECT_EQ(false, is_ai_chat_button_shown(incognito_browser));
}
IN_PROC_BROWSER_TEST_F(BraveToolbarViewTest_AIChatEnabled,
                       AIChatButtonVisibility_GuestProfile) {
  // Open a Guest window.
  EXPECT_EQ(1U, GlobalBrowserCollection::GetInstance()->GetSize());
  ui_test_utils::BrowserCreatedObserver browser_creation_observer;
  profiles::SwitchToGuestProfile(base::DoNothing());
  browser_creation_observer.Wait();
  EXPECT_EQ(2U, GlobalBrowserCollection::GetInstance()->GetSize());

  // Retrieve the new Guest profile.
  Profile* guest = g_browser_process->profile_manager()->GetProfileByPath(
      ProfileManager::GetGuestProfilePath());

  // Access the browser with the Guest profile and re-init test for it.
  BrowserWindowInterface* browser = ui_test_utils::FindAnyBrowser(guest, true);
  ASSERT_TRUE(browser);
  Init(browser);
  EXPECT_EQ(false, is_ai_chat_button_shown(browser));
}

IN_PROC_BROWSER_TEST_F(BraveToolbarViewTest_AIChatDisabled,
                       AIChatButtonVisibility) {
  // Button is always hidden when feature flag is disabled
  EXPECT_FALSE(is_ai_chat_button_shown(browser()));
}
#endif

// When the toolbar is narrowed, Brave optional buttons (bookmark, side panel)
// must collapse to zero width before the location bar is forced below its
// minimum size. This exercises SetBraveButtonFlexBehavior() and the additive
// GetMinimumSize() in BraveLocationBarView.
IN_PROC_BROWSER_TEST_F(BraveToolbarViewTest,
                       BraveButtonsCollapseBeforeLocationBarShrinks) {
  auto* location_bar =
      static_cast<BraveLocationBarView*>(toolbar_view_->location_bar());
  ASSERT_NE(location_bar, nullptr);
  const int location_bar_min = location_bar->GetMinimumSize().width();

  // Narrow the toolbar to just above the location bar minimum so that Brave
  // optional buttons must be evicted to satisfy the location bar's minimum.
  auto toolbar_bounds = toolbar_view_->bounds();
  toolbar_bounds.set_width(location_bar_min + 150);
  toolbar_view_->SetBoundsRect(toolbar_bounds);

  EXPECT_FALSE(toolbar_view_->bookmark_button()->GetVisible());
  EXPECT_FALSE(toolbar_view_->side_panel_button()->GetVisible());
  EXPECT_GE(location_bar->width(), location_bar_min)
      << "location bar width: " << location_bar->width()
      << ", min: " << location_bar_min;
}

IN_PROC_BROWSER_TEST_F(BraveToolbarViewTest, ToolbarDividerNotShownTest) {
  // As we don't use divider in toolbar, it should be null always.
  EXPECT_TRUE(!toolbar_view_->toolbar_divider_for_testing());
}

IN_PROC_BROWSER_TEST_F(BraveToolbarViewTest, ToolbarCornerRadiusTest) {
  // Check toolbar corner radius is always kTabstripCurve regardless of active
  // tab index.
  auto* custom_corners_background =
      static_cast<CustomCornersBackground*>(toolbar_view_->background());
  EXPECT_EQ(0, browser()->tab_strip_model()->active_index());
  EXPECT_EQ(
      custom_corners_background->GetCorners()[CornerOrientation::kTopLeading]
          .type,
      CustomCornersBackground::CornerType::kRoundedWithBackground);
  EXPECT_EQ(
      custom_corners_background->GetCorners()[CornerOrientation::kTopTrailing]
          .type,
      CustomCornersBackground::CornerType::kRoundedWithBackground);

  chrome::AddTabAt(browser(), GURL(), -1, /*foreground*/ true);
  EXPECT_EQ(1, browser()->tab_strip_model()->active_index());
  EXPECT_EQ(
      custom_corners_background->GetCorners()[CornerOrientation::kTopLeading]
          .type,
      CustomCornersBackground::CornerType::kRoundedWithBackground);
  EXPECT_EQ(
      custom_corners_background->GetCorners()[CornerOrientation::kTopTrailing]
          .type,
      CustomCornersBackground::CornerType::kRoundedWithBackground);
}

IN_PROC_BROWSER_TEST_F(BraveToolbarViewTest,
                       AvatarButtonNotShownSingleProfile) {
  EXPECT_EQ(false, is_avatar_button_shown());
}

IN_PROC_BROWSER_TEST_F(BraveToolbarViewTest, SplitTabsToolbarButtonTest) {
  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser());
  SplitTabsToolbarButton* split_tabs_toolbar_button =
      browser_view->toolbar()->split_tabs_.get();
  ASSERT_TRUE(split_tabs_toolbar_button);

  // Check our menu model is used for split button.
  auto* menu_model = static_cast<BraveSplitTabMenuModel*>(
      split_tabs_toolbar_button->split_tab_menu_.get());

  // This id calc is copied from GetCommandIdInt() at split_tab_menu_model.cc
  // Check that method if test failed.
  int command_id =
      ExistingBaseSubMenuModel::kMinSplitTabMenuModelCommandId +
      static_cast<int>(SplitTabMenuModel::CommandId::kReversePosition);
  EXPECT_EQ(l10n_util::GetStringUTF16(IDS_IDC_SWAP_SPLIT_VIEW),
            menu_model->GetLabelForCommandId(command_id));
}

// Test private/tor window's profile avatar text when multiple windows
// are opened.
IN_PROC_BROWSER_TEST_F(BraveToolbarViewTest, AvatarButtonTextWithOTRTest) {
  auto* incognito_browser = CreateIncognitoBrowser(browser()->GetProfile());
  auto* private_avatar_button = GetAvatarToolbarButton(incognito_browser);
  private_avatar_button->UpdateText();
  EXPECT_EQ(std::u16string(), private_avatar_button->GetText());

  chrome::OpenEmptyWindow(incognito_browser->GetProfile());
  EXPECT_EQ(u"2", private_avatar_button->GetText());

#if BUILDFLAG(ENABLE_TOR)
  auto* tor_browser =
      TorProfileManager::SwitchToTorProfile(browser()->GetProfile());
  auto* tor_avatar_button = GetAvatarToolbarButton(tor_browser);
  EXPECT_EQ(l10n_util::GetStringUTF16(IDS_TOR_AVATAR_BUTTON_LABEL),
            tor_avatar_button->GetText());

  chrome::OpenEmptyWindow(tor_browser->GetProfile());
  EXPECT_EQ(l10n_util::GetStringFUTF16(IDS_TOR_AVATAR_BUTTON_LABEL_COUNT, u"2"),
            tor_avatar_button->GetText());
#endif
}

IN_PROC_BROWSER_TEST_F(BraveToolbarViewTest, AvatarButtonIsShownGuestProfile) {
  // Open a Guest window.
  EXPECT_EQ(1U, GlobalBrowserCollection::GetInstance()->GetSize());
  ui_test_utils::BrowserCreatedObserver browser_creation_observer;
  profiles::SwitchToGuestProfile(base::DoNothing());
  browser_creation_observer.Wait();
  EXPECT_EQ(2U, GlobalBrowserCollection::GetInstance()->GetSize());

  // Retrieve the new Guest profile.
  Profile* guest = g_browser_process->profile_manager()->GetProfileByPath(
      ProfileManager::GetGuestProfilePath());

  // Access the browser with the Guest profile and re-init test for it.
  BrowserWindowInterface* browser = ui_test_utils::FindAnyBrowser(guest, true);
  ASSERT_TRUE(browser);
  Init(browser);
  EXPECT_EQ(true, is_avatar_button_shown());
}

IN_PROC_BROWSER_TEST_F(BraveToolbarViewTest,
                       AvatarButtonIsShownMultipleProfiles) {
  // Should not be shown in first profile, at first
  EXPECT_EQ(false, is_avatar_button_shown());

  // Create an additional profile.
  ProfileManager* profile_manager = g_browser_process->profile_manager();
  ProfileAttributesStorage& storage =
      profile_manager->GetProfileAttributesStorage();
  base::FilePath current_profile_path = browser()->GetProfile()->GetPath();
  base::FilePath new_path = profile_manager->GenerateNextProfileDirectoryPath();
  Profile& new_profile =
      profiles::testing::CreateProfileSync(profile_manager, new_path);
  ASSERT_EQ(2u, storage.GetNumberOfProfiles());

  // check it's now shown in first profile
  EXPECT_EQ(true, is_avatar_button_shown());

  // Open the new profile
  EXPECT_EQ(1U, GlobalBrowserCollection::GetInstance()->GetSize());
  ui_test_utils::BrowserCreatedObserver browser_creation_observer;
  profiles::OpenBrowserWindowForProfile(
      base::DoNothing(),
      /*always_create=*/false,
      /*is_new_profile=*/true, /*open_command_line_urls=*/false, &new_profile);
  browser_creation_observer.Wait();
  EXPECT_EQ(2U, GlobalBrowserCollection::GetInstance()->GetSize());

  // Check it's shown in second profile
  BrowserWindowInterface* browser =
      ui_test_utils::FindAnyBrowser(&new_profile, true);
  ASSERT_TRUE(browser);
  Init(browser);
  EXPECT_EQ(true, is_avatar_button_shown());

  // Check avatar is positioned at the right before app menu button.
  auto* avatar = static_cast<AvatarToolbarButton*>(
      toolbar_button_provider_->GetAvatarToolbarButtonInterface());
  ASSERT_TRUE(!!avatar);
  views::View* app_menu = toolbar_view_->app_menu_button();
  ASSERT_TRUE(!!app_menu);
  const auto avatar_index = toolbar_view_->GetIndexOf(avatar);
  const auto app_menu_index = toolbar_view_->GetIndexOf(app_menu);
  ASSERT_TRUE(avatar_index.has_value());
  ASSERT_TRUE(app_menu_index.has_value());
  EXPECT_EQ(*avatar_index + 1, *app_menu_index);

  // Check avatar button's size.
  const int avatar_size =
      GetLayoutConstant(LayoutConstant::kToolbarButtonHeight);
  EXPECT_EQ(gfx::Size(avatar_size, avatar_size), avatar->size());
}

// Check no crash when clicking private window's avatar button.
IN_PROC_BROWSER_TEST_F(BraveToolbarViewTest, ClickAvatarButtonTest) {
  auto* incognito_browser = CreateIncognitoBrowser(browser()->GetProfile());
  auto* avatar_button = static_cast<AvatarToolbarButton*>(
      BrowserView::GetBrowserViewForBrowser(incognito_browser)
          ->toolbar_button_provider()
          ->GetAvatarToolbarButtonInterface());
  EXPECT_TRUE(avatar_button->GetVisible());
  avatar_button->button_controller()->NotifyClick();
}

IN_PROC_BROWSER_TEST_F(BraveToolbarViewTest,
                       BookmarkButtonCanBeToggledWithPref) {
  auto* prefs = browser()->GetProfile()->GetPrefs();

  // By default, the button should be shown.
  EXPECT_TRUE(prefs->GetBoolean(kShowBookmarksButton));
  EXPECT_TRUE(is_bookmark_button_shown());

  // Hide button.
  prefs->SetBoolean(kShowBookmarksButton, false);
  EXPECT_FALSE(is_bookmark_button_shown());

  // Reshowing the button should also work.
  prefs->SetBoolean(kShowBookmarksButton, true);
  EXPECT_TRUE(is_bookmark_button_shown());
}

IN_PROC_BROWSER_TEST_F(BraveToolbarViewTest,
                       ScreenshotButtonCanBeToggledWithPref) {
  auto* prefs = browser()->GetProfile()->GetPrefs();
  ASSERT_TRUE(screenshot_button());

  // By default, the button should be hidden.
  EXPECT_FALSE(prefs->GetBoolean(kShowScreenshotButton));
  EXPECT_FALSE(screenshot_button()->GetVisible());

  // Showing the button should work.
  prefs->SetBoolean(kShowScreenshotButton, true);
  EXPECT_TRUE(screenshot_button()->GetVisible());

  // Hiding it again should also work.
  prefs->SetBoolean(kShowScreenshotButton, false);
  EXPECT_FALSE(screenshot_button()->GetVisible());
}

IN_PROC_BROWSER_TEST_F(BraveToolbarViewTest,
                       NightModeButtonCanBeToggledWithPref) {
  auto* prefs = browser()->GetProfile()->GetPrefs();
  NightModeButton* button = toolbar_view_->night_mode_button();
  ASSERT_TRUE(button);

  // By default, the button should be hidden.
  EXPECT_FALSE(prefs->GetBoolean(night_mode::prefs::kShowNightModeButton));
  EXPECT_FALSE(button->GetVisible());

  prefs->SetBoolean(night_mode::prefs::kShowNightModeButton, true);
  EXPECT_TRUE(button->GetVisible());

  prefs->SetBoolean(night_mode::prefs::kShowNightModeButton, false);
  EXPECT_FALSE(button->GetVisible());
}

// Clicking the button turns Night Mode on if it's off, then turns it off and
// on for the active tab's host, which the icon and tooltip follow.
IN_PROC_BROWSER_TEST_F(BraveToolbarViewTest, NightModeButtonTogglesSite) {
  auto* prefs = browser()->GetProfile()->GetPrefs();
  NightModeButton* button = toolbar_view_->night_mode_button();
  ASSERT_TRUE(button);
  ThemeServiceFactory::GetForProfile(browser()->GetProfile())
      ->SetBrowserColorScheme(ThemeService::BrowserColorScheme::kDark);
  prefs->SetBoolean(night_mode::prefs::kShowNightModeButton, true);
  prefs->SetBoolean(prefs::kWebKitForceDarkModeEnabled, false);

  // The initial tab isn't an http(s) page, so the button is disabled.
  EXPECT_FALSE(button->GetEnabled());

  embedded_test_server()->ServeFilesFromSourceDirectory("chrome/test/data");
  ASSERT_TRUE(embedded_test_server()->Start());
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("/simple.html")));
  EXPECT_TRUE(button->GetEnabled());
  EXPECT_EQ(button->state_for_testing(), NightModeButton::State::kOff);
  EXPECT_EQ(
      button->GetTooltipText(),
      l10n_util::GetStringUTF16(IDS_BRAVE_NIGHT_MODE_TOOLBAR_BUTTON_TURN_ON));

  auto click = [&] {
    views::test::ButtonTestApi(button).NotifyClick(ui::MouseEvent(
        ui::EventType::kMousePressed, gfx::PointF(), gfx::PointF(),
        base::TimeTicks::Now(), ui::EF_LEFT_MOUSE_BUTTON, 0));
  };

  click();
  EXPECT_TRUE(prefs->GetBoolean(prefs::kWebKitForceDarkModeEnabled));
  EXPECT_EQ(button->state_for_testing(),
            NightModeButton::State::kActiveForSite);
  EXPECT_EQ(button->GetTooltipText(),
            l10n_util::GetStringUTF16(
                IDS_BRAVE_NIGHT_MODE_TOOLBAR_BUTTON_TURN_OFF_FOR_SITE));

  click();
  EXPECT_TRUE(prefs->GetBoolean(prefs::kWebKitForceDarkModeEnabled));
  EXPECT_EQ(button->state_for_testing(),
            NightModeButton::State::kExcludedForSite);
  EXPECT_EQ(button->GetTooltipText(),
            l10n_util::GetStringUTF16(
                IDS_BRAVE_NIGHT_MODE_TOOLBAR_BUTTON_TURN_ON_FOR_SITE));

  // A new tab on another page reflects that page's state. Night Mode never
  // darkens WebUI.
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), GURL("chrome://version"),
      ui::mojom::WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  EXPECT_FALSE(button->GetEnabled());
  EXPECT_EQ(button->state_for_testing(),
            NightModeButton::State::kNotApplicable);
  EXPECT_EQ(button->GetTooltipText(),
            l10n_util::GetStringUTF16(
                IDS_BRAVE_NIGHT_MODE_TOOLBAR_BUTTON_NOT_APPLICABLE));

  browser()->tab_strip_model()->ActivateTabAt(0);
  EXPECT_TRUE(button->GetEnabled());
  EXPECT_EQ(button->state_for_testing(),
            NightModeButton::State::kExcludedForSite);

  click();
  EXPECT_EQ(button->state_for_testing(),
            NightModeButton::State::kActiveForSite);
}

// Night Mode only darkens pages while the browser uses a dark theme, so the
// button is disabled otherwise. Private windows always use a dark theme.
IN_PROC_BROWSER_TEST_F(BraveToolbarViewTest, NightModeButtonNeedsDarkTheme) {
  ui::MockOsSettingsProvider os_settings_provider;
  os_settings_provider.SetPreferredColorScheme(
      ui::NativeTheme::PreferredColorScheme::kLight);
  ThemeService* theme_service =
      ThemeServiceFactory::GetForProfile(browser()->GetProfile());
  theme_service->SetBrowserColorScheme(ThemeService::BrowserColorScheme::kDark);
  auto* prefs = browser()->GetProfile()->GetPrefs();
  prefs->SetBoolean(night_mode::prefs::kShowNightModeButton, true);
  prefs->SetBoolean(prefs::kWebKitForceDarkModeEnabled, true);
  NightModeButton* button = toolbar_view_->night_mode_button();
  ASSERT_TRUE(button);

  // Theme changes may reach the button asynchronously.
  auto wait_for_state = [](NightModeButton* button,
                           NightModeButton::State state) {
    return base::test::RunUntil([&] {
      return button->state_for_testing() == state &&
             button->GetEnabled() ==
                 (state != NightModeButton::State::kNeedsDarkTheme);
    });
  };

  embedded_test_server()->ServeFilesFromSourceDirectory("chrome/test/data");
  ASSERT_TRUE(embedded_test_server()->Start());
  const GURL url = embedded_test_server()->GetURL("/simple.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  ASSERT_TRUE(wait_for_state(button, NightModeButton::State::kActiveForSite));

  theme_service->SetBrowserColorScheme(
      ThemeService::BrowserColorScheme::kLight);
  ASSERT_TRUE(wait_for_state(button, NightModeButton::State::kNeedsDarkTheme));
  EXPECT_EQ(button->GetTooltipText(),
            l10n_util::GetStringUTF16(
                IDS_BRAVE_NIGHT_MODE_TOOLBAR_BUTTON_NEEDS_DARK_THEME));

  // With the Device theme, the button follows the OS theme.
  theme_service->SetBrowserColorScheme(
      ThemeService::BrowserColorScheme::kSystem);
  os_settings_provider.SetPreferredColorScheme(
      ui::NativeTheme::PreferredColorScheme::kDark);
  ASSERT_TRUE(wait_for_state(button, NightModeButton::State::kActiveForSite));

  os_settings_provider.SetPreferredColorScheme(
      ui::NativeTheme::PreferredColorScheme::kLight);
  ASSERT_TRUE(wait_for_state(button, NightModeButton::State::kNeedsDarkTheme));

  // A private window's button stays enabled with a light theme.
  auto* private_browser = CreateIncognitoBrowser(browser()->GetProfile());
  ASSERT_TRUE(ui_test_utils::NavigateToURL(private_browser, url));
  auto* private_toolbar = views::AsViewClass<BraveToolbarView>(
      BrowserView::GetBrowserViewForBrowser(private_browser)->toolbar());
  ASSERT_TRUE(private_toolbar);
  NightModeButton* private_button = private_toolbar->night_mode_button();
  ASSERT_TRUE(private_button);
  ASSERT_TRUE(
      wait_for_state(private_button, NightModeButton::State::kActiveForSite));

  theme_service->SetBrowserColorScheme(
      ThemeService::BrowserColorScheme::kLight);
  private_button->UpdateState();
  EXPECT_EQ(private_button->state_for_testing(),
            NightModeButton::State::kActiveForSite);
  EXPECT_TRUE(private_button->GetEnabled());
}

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
IN_PROC_BROWSER_TEST_F(BraveToolbarViewTest,
                       WalletButtonCanBeToggledWithPrefInPrivateTabs) {
  auto* incognito_browser = CreateIncognitoBrowser(browser()->GetProfile());
  auto* incognito_prefs = incognito_browser->GetProfile()->GetPrefs();
  auto* normal_prefs = browser()->GetProfile()->GetPrefs();

  // By default, the button in normal window should be shown.
  EXPECT_TRUE(is_wallet_button_shown(browser()));

  // By default, the button in private window should be hidden.
  EXPECT_FALSE(incognito_prefs->GetBoolean(
      brave_wallet::kBraveWalletPrivateWindowsEnabled));
  EXPECT_FALSE(is_wallet_button_shown(incognito_browser));

  // Turn on brave wallet in private tabs should reveal the button in private
  // window.
  incognito_prefs->SetBoolean(brave_wallet::kBraveWalletPrivateWindowsEnabled,
                              true);
  EXPECT_TRUE(is_wallet_button_shown(incognito_browser));

  // Turning off wallet icon should hide icon on both windows.
  normal_prefs->SetBoolean(brave_wallet::kShowWalletIconOnToolbar, false);
  EXPECT_FALSE(is_wallet_button_shown(browser()));
  EXPECT_FALSE(is_wallet_button_shown(incognito_browser));

  // Turn on wallet icon should show icons on both windows.
  incognito_prefs->SetBoolean(brave_wallet::kShowWalletIconOnToolbar, true);
  EXPECT_TRUE(is_wallet_button_shown(browser()));
  EXPECT_TRUE(is_wallet_button_shown(incognito_browser));

  // Turning off brave wallet in private tabs should hide it again.
  incognito_prefs->SetBoolean(brave_wallet::kBraveWalletPrivateWindowsEnabled,
                              false);
  EXPECT_FALSE(is_wallet_button_shown(incognito_browser));

  // Normal winwow still has visible button.
  EXPECT_TRUE(is_wallet_button_shown(browser()));
}
#endif  // BUILDFLAG(ENABLE_BRAVE_WALLET)

IN_PROC_BROWSER_TEST_F(BraveToolbarViewTest,
                       VerticalTabToggleButtonVisibility) {
  auto* prefs = browser()->GetProfile()->GetPrefs();
  auto* button = toolbar_view_->vertical_tab_toggle_button();
  ASSERT_TRUE(button);

  // By default, vertical tabs is disabled, so button is not visible.
  EXPECT_FALSE(prefs->GetBoolean(prefs::kBraveVerticalTabsEnabled));
  EXPECT_FALSE(button->GetVisible());

  // Enable vertical tabs - button should become visible.
  prefs->SetBoolean(prefs::kBraveVerticalTabsEnabled, true);
  EXPECT_TRUE(button->GetVisible());

  // Disable vertical tabs - button should be hidden again.
  prefs->SetBoolean(prefs::kBraveVerticalTabsEnabled, false);
  EXPECT_FALSE(button->GetVisible());
}

IN_PROC_BROWSER_TEST_F(BraveToolbarViewTest,
                       VerticalTabTogglePlacementRespectsTabsOnRight) {
  auto* prefs = browser()->GetProfile()->GetPrefs();
  prefs->SetBoolean(prefs::kBraveVerticalTabsEnabled, true);

  prefs->SetBoolean(prefs::kVerticalTabsOnRight, false);
  RunScheduledLayouts();
  auto* toggle = toolbar_view_->vertical_tab_toggle_button();
  ASSERT_TRUE(toggle) << "vertical tabs enabled, kVerticalTabsOnRight=false";
  const auto ix_left_side = toolbar_view_->GetIndexOf(toggle);
  ASSERT_TRUE(ix_left_side.has_value())
      << "toggle missing from toolbar (kVerticalTabsOnRight=false)";
  EXPECT_EQ(*ix_left_side, 0u)
      << "with kVerticalTabsOnRight=false, toggle should be pinned to child "
         "index 0 (leading toolbar edge), not derived from back button index";

  prefs->SetBoolean(prefs::kVerticalTabsOnRight, true);
  RunScheduledLayouts();
  const auto ix_on_right = toolbar_view_->GetIndexOf(toggle);
  ASSERT_TRUE(ix_on_right.has_value())
      << "toggle missing from toolbar (kVerticalTabsOnRight=true)";

  views::View* menu = toolbar_view_->app_menu_button();
  ASSERT_TRUE(menu);
  const auto menu_ix = toolbar_view_->GetIndexOf(menu);
  ASSERT_TRUE(menu_ix.has_value() && *menu_ix > 0)
      << "app menu button must be a non-leading child of the toolbar ";

  EXPECT_EQ(*ix_on_right, *menu_ix - 1)
      << "with kVerticalTabsOnRight=true, toggle should sit immediately "
         "before the app menu (toggle_ix="
      << *ix_on_right << ", menu_ix=" << *menu_ix << ")";
  EXPECT_LT(*ix_left_side, *ix_on_right)
      << "toggle should move to a higher index when switching from "
         "kVerticalTabsOnRight=false to true (left_ix="
      << *ix_left_side << ", right_ix=" << *ix_on_right << ")";
}

// Variant of BraveToolbarViewTest that forces the UI direction to RTL via
// --force-ui-direction=rtl so we can verify that toggle placement stays on the
// same physical side as the vertical tab strip when the toolbar's horizontal
// FlexLayout mirrors child indices.
class BraveToolbarViewRTLTest : public BraveToolbarViewTest {
 public:
  void SetUpCommandLine(base::CommandLine* command_line) override {
    InProcessBrowserTest::SetUpCommandLine(command_line);
    command_line->AppendSwitchASCII(::switches::kForceUIDirection,
                                    ::switches::kForceDirectionRTL);
  }
};

IN_PROC_BROWSER_TEST_F(BraveToolbarViewRTLTest,
                       RtlInvertsVerticalTabTogglePlacement) {
  ASSERT_TRUE(base::i18n::IsRTL())
      << "--force-ui-direction=rtl should make IsRTL() true";

  auto* prefs = browser()->GetProfile()->GetPrefs();
  prefs->SetBoolean(prefs::kBraveVerticalTabsEnabled, true);

  // In RTL, the strip placed by kVerticalTabsOnRight=false is physically on
  // the left; the toolbar mirrors child indices, so a toggle that
  // should appear visually on the left needs to sit at the trailing logical
  // slot (just before the app menu).
  prefs->SetBoolean(prefs::kVerticalTabsOnRight, false);
  RunScheduledLayouts();
  auto* toggle = toolbar_view_->vertical_tab_toggle_button();
  ASSERT_TRUE(toggle) << "vertical tabs enabled in RTL with on-left pref";

  views::View* menu = toolbar_view_->app_menu_button();
  ASSERT_TRUE(menu);
  const auto menu_ix_left = toolbar_view_->GetIndexOf(menu);
  ASSERT_TRUE(menu_ix_left.has_value() && *menu_ix_left > 0)
      << "app menu button must be a non-leading child of the toolbar "
         "(RTL, on-left)";

  const auto ix_rtl_on_left = toolbar_view_->GetIndexOf(toggle);
  ASSERT_TRUE(ix_rtl_on_left.has_value())
      << "toggle missing from toolbar (RTL, kVerticalTabsOnRight=false)";
  EXPECT_EQ(*ix_rtl_on_left, *menu_ix_left - 1)
      << "in RTL, on-left strip should map to toggle at app-menu-1 (toggle_ix="
      << *ix_rtl_on_left << ", menu_ix=" << *menu_ix_left << ")";

  // In RTL, the strip placed by kVerticalTabsOnRight=true is physically on the
  // right; logical child index 0 mirrors to the visual right edge.
  prefs->SetBoolean(prefs::kVerticalTabsOnRight, true);
  RunScheduledLayouts();
  const auto ix_rtl_on_right = toolbar_view_->GetIndexOf(toggle);
  ASSERT_TRUE(ix_rtl_on_right.has_value())
      << "toggle missing from toolbar (RTL, kVerticalTabsOnRight=true)";
  EXPECT_EQ(*ix_rtl_on_right, 0u)
      << "in RTL, on-right strip should map to toggle at leading logical "
         "index 0 (visual right edge), got "
      << *ix_rtl_on_right;
  EXPECT_LT(*ix_rtl_on_right, *ix_rtl_on_left)
      << "in RTL, switching from on-left to on-right should *decrease* the "
         "toggle's logical index (on_left_ix="
      << *ix_rtl_on_left << ", on_right_ix=" << *ix_rtl_on_right << ")";
}

// Verifies that toggling the compact pref at runtime resizes the toolbar and
// the location bar.
IN_PROC_BROWSER_TEST_F(BraveToolbarViewTest, ResizesWithCompactModeToggle) {
  auto* location_bar = toolbar_view_->location_bar_view();
  ASSERT_NE(location_bar, nullptr);
  auto* local_state = g_browser_process->local_state();

  local_state->SetBoolean(brave_tabs::kCompactHorizontalTabs, false);
  toolbar_view_->InvalidateLayout();
  RunScheduledLayouts();
  const int default_height = location_bar->height();
  EXPECT_EQ(default_height,
            GetLayoutConstant(LayoutConstant::kLocationBarHeight));

  local_state->SetBoolean(brave_tabs::kCompactHorizontalTabs, true);
  RunScheduledLayouts();
  const int compact_height = location_bar->height();
  EXPECT_EQ(compact_height,
            GetLayoutConstant(LayoutConstant::kLocationBarHeight));
  EXPECT_LT(compact_height, default_height);

  local_state->SetBoolean(brave_tabs::kCompactHorizontalTabs, false);
  RunScheduledLayouts();
  EXPECT_EQ(location_bar->height(),
            GetLayoutConstant(LayoutConstant::kLocationBarHeight));
}

// Verifies that UpdateHorizontalPadding() keeps the toolbar border
// in sync with GetLeadingTrailingCaptionButtonWidth() across state changes.
// Guards against the Qt-theme regression where a fixed estimate was used
// instead of real button bounds, causing caption buttons to overlap the
// toolbar.
IN_PROC_BROWSER_TEST_F(BraveToolbarViewTest,
                       ToolbarPaddingMatchesFrameLayoutParams) {
  auto* browser_widget =
      BrowserView::GetBrowserViewForBrowser(browser())->browser_widget();
  auto* prefs = browser()->GetProfile()->GetPrefs();

  // Default: vertical tabs disabled — no border.
  EXPECT_FALSE(toolbar_view_->GetBorder())
      << "default state (vertical tabs disabled)";

  // Enable vertical tabs, hide title bar.
  prefs->SetBoolean(prefs::kBraveVerticalTabsEnabled, true);
  prefs->SetBoolean(prefs::kVerticalTabsShowTitleOnWindow, false);
  RunScheduledLayouts();

  auto [expected_left, expected_right] =
      tabs::utils::GetLeadingTrailingCaptionButtonWidth(browser_widget);

  // If both exclusions are zero (headless / no caption buttons) the early-
  // return optimisation may leave the border as null — treat null as zero.
  const auto* border = toolbar_view_->GetBorder();
  const gfx::Insets actual = border ? border->GetInsets() : gfx::Insets();
  EXPECT_EQ(actual.left(), expected_left)
      << "after enabling vertical tabs, hiding title bar";
  EXPECT_EQ(actual.right(), expected_right)
      << "after enabling vertical tabs, hiding title bar";

  // Show title bar → padding cleared.
  prefs->SetBoolean(prefs::kVerticalTabsShowTitleOnWindow, true);
  RunScheduledLayouts();
  EXPECT_FALSE(toolbar_view_->GetBorder())
      << "after enabling vertical tabs, showing title bar";

  // Hide title bar again, then disable vertical tabs → padding cleared.
  prefs->SetBoolean(prefs::kVerticalTabsShowTitleOnWindow, false);
  prefs->SetBoolean(prefs::kBraveVerticalTabsEnabled, false);
  RunScheduledLayouts();
  EXPECT_FALSE(toolbar_view_->GetBorder()) << "after disabling vertical tabs";
}

// ---- Workspaces toolbar button tests ----------------------------------------

class BraveToolbarViewTest_WorkspacesEnabled : public BraveToolbarViewTest {
 public:
  BraveToolbarViewTest_WorkspacesEnabled() {
    scoped_feature_list_.InitAndEnableFeature(features::kWorkspaces);
  }

 protected:
  base::test::ScopedFeatureList scoped_feature_list_;
};

class BraveToolbarViewTest_WorkspacesDisabled : public BraveToolbarViewTest {
 public:
  BraveToolbarViewTest_WorkspacesDisabled() {
    scoped_feature_list_.InitAndDisableFeature(features::kWorkspaces);
  }

 protected:
  base::test::ScopedFeatureList scoped_feature_list_;
};

// Without kWorkspaces the button is never created.
IN_PROC_BROWSER_TEST_F(BraveToolbarViewTest_WorkspacesDisabled,
                       WorkspacesButtonAbsentWhenFeatureDisabled) {
  EXPECT_EQ(toolbar_view_->workspaces_button_for_testing(), nullptr);
}

// The workspaces button is visible only while vertical tabs are active.
IN_PROC_BROWSER_TEST_F(BraveToolbarViewTest_WorkspacesEnabled,
                       WorkspacesButtonVisibilityTracksVerticalTabs) {
  auto* prefs = browser()->GetProfile()->GetPrefs();
  auto* button = toolbar_view_->workspaces_button_for_testing();
  ASSERT_TRUE(button);

  // Vertical tabs are off by default — button should be hidden.
  EXPECT_FALSE(prefs->GetBoolean(prefs::kBraveVerticalTabsEnabled));
  EXPECT_FALSE(button->GetVisible());

  // Enable vertical tabs — button should become visible.
  prefs->SetBoolean(prefs::kBraveVerticalTabsEnabled, true);
  EXPECT_TRUE(button->GetVisible());

  // Disable vertical tabs — button should hide again.
  prefs->SetBoolean(prefs::kBraveVerticalTabsEnabled, false);
  EXPECT_FALSE(button->GetVisible());
}

// The workspaces button always sits immediately after the vertical tab toggle
// in the toolbar's child order, regardless of whether the tab strip is on the
// left or right and even when the toggle itself is hidden (vertical tabs
// disabled). GetIndexOf works on all children regardless of visibility, so the
// ordering invariant can be verified in each state.
IN_PROC_BROWSER_TEST_F(BraveToolbarViewTest_WorkspacesEnabled,
                       WorkspacesButtonAlwaysImmediatelyAfterToggle) {
  auto* prefs = browser()->GetProfile()->GetPrefs();
  auto* toggle = toolbar_view_->vertical_tab_toggle_button();
  auto* workspaces = toolbar_view_->workspaces_button_for_testing();
  ASSERT_TRUE(toggle);
  ASSERT_TRUE(workspaces);

  // ---- Tabs on the left (default) ----
  prefs->SetBoolean(prefs::kBraveVerticalTabsEnabled, true);
  prefs->SetBoolean(prefs::kVerticalTabsOnRight, false);
  RunScheduledLayouts();

  const auto toggle_ix_left = toolbar_view_->GetIndexOf(toggle);
  const auto workspace_ix_left = toolbar_view_->GetIndexOf(workspaces);
  ASSERT_TRUE(toggle_ix_left.has_value())
      << "toggle missing from toolbar (tabs on left)";
  ASSERT_TRUE(workspace_ix_left.has_value())
      << "workspaces button missing from toolbar (tabs on left)";
  EXPECT_EQ(*workspace_ix_left, *toggle_ix_left + 1)
      << "workspaces button should be immediately after toggle (tabs on left)";

  // ---- Tabs on the right ----
  prefs->SetBoolean(prefs::kVerticalTabsOnRight, true);
  RunScheduledLayouts();

  const auto toggle_ix_right = toolbar_view_->GetIndexOf(toggle);
  const auto workspace_ix_right = toolbar_view_->GetIndexOf(workspaces);
  ASSERT_TRUE(toggle_ix_right.has_value())
      << "toggle missing from toolbar (tabs on right)";
  ASSERT_TRUE(workspace_ix_right.has_value())
      << "workspaces button missing from toolbar (tabs on right)";
  EXPECT_EQ(*workspace_ix_right, *toggle_ix_right + 1)
      << "workspaces button should be immediately after toggle (tabs on right)";

  // ---- Toggle hidden (vertical tabs disabled) ----
  // Both buttons become invisible, but they stay in the hierarchy. The child
  // order must still be maintained so re-enabling snaps back correctly.
  prefs->SetBoolean(prefs::kBraveVerticalTabsEnabled, false);
  RunScheduledLayouts();

  EXPECT_FALSE(toggle->GetVisible()) << "toggle should be hidden";
  EXPECT_FALSE(workspaces->GetVisible())
      << "workspaces button should be hidden";

  const auto toggle_ix_hidden = toolbar_view_->GetIndexOf(toggle);
  const auto workspace_ix_hidden = toolbar_view_->GetIndexOf(workspaces);
  ASSERT_TRUE(toggle_ix_hidden.has_value())
      << "toggle unexpectedly removed from toolbar when hidden";
  ASSERT_TRUE(workspace_ix_hidden.has_value())
      << "workspaces button unexpectedly removed from toolbar when hidden";
  EXPECT_EQ(*workspace_ix_hidden, *toggle_ix_hidden + 1)
      << "workspaces button should remain immediately after toggle even when "
         "both are hidden";
}

// The workspaces button is not created for private browsing windows.
IN_PROC_BROWSER_TEST_F(BraveToolbarViewTest_WorkspacesEnabled,
                       WorkspacesButtonAbsentInPrivateBrowsing) {
  auto* incognito_browser = CreateIncognitoBrowser(browser()->GetProfile());
  auto* incognito_view =
      BrowserView::GetBrowserViewForBrowser(incognito_browser);
  auto* incognito_toolbar =
      static_cast<BraveToolbarView*>(incognito_view->toolbar());
  EXPECT_EQ(incognito_toolbar->workspaces_button_for_testing(), nullptr);
}

// The workspaces button is not created for guest windows. Guest profiles are
// off-the-record (IsOffTheRecord() == true), so they hit the same guard as
// private browsing windows.
IN_PROC_BROWSER_TEST_F(BraveToolbarViewTest_WorkspacesEnabled,
                       WorkspacesButtonAbsentInGuestBrowsing) {
  auto* guest_browser = CreateGuestBrowser();
  auto* guest_view = BrowserView::GetBrowserViewForBrowser(guest_browser);
  auto* guest_toolbar = static_cast<BraveToolbarView*>(guest_view->toolbar());
  EXPECT_EQ(guest_toolbar->workspaces_button_for_testing(), nullptr);
}
