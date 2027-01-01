/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/toolbar/brave_app_menu_model.h"

#include <algorithm>
#include <optional>
#include <vector>

#include "base/check.h"
#include "base/functional/callback_helpers.h"
#include "base/test/scoped_feature_list.h"
#include "brave/app/brave_command_ids.h"
#include "brave/browser/ui/brave_browser_command_controller.h"
#include "brave/browser/ui/browser_commands.h"
#include "brave/components/ai_chat/core/common/buildflags/buildflags.h"
#include "brave/components/brave_account/features.h"
#include "brave/components/brave_vpn/common/buildflags/buildflags.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/email_aliases/buildflags/buildflags.h"
#include "brave/components/sidebar/buildflags/buildflags.h"
#include "brave/components/skus/common/features.h"
#include "brave/components/tor/buildflags/buildflags.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/enterprise/browser_management/management_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_window.h"
#include "chrome/browser/ui/tabs/recent_tabs_sub_menu_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/policy/core/common/management/scoped_management_service_override_for_testing.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/test_utils.h"

#if BUILDFLAG(ENABLE_AI_CHAT)
#include "brave/components/ai_chat/core/common/features.h"
#endif

#if BUILDFLAG(ENABLE_BRAVE_VPN)
#include "brave/browser/brave_vpn/brave_vpn_service_factory.h"
#include "brave/components/brave_vpn/browser/brave_vpn_service.h"
#include "brave/components/brave_vpn/common/features.h"
#endif

#if BUILDFLAG(ENABLE_EMAIL_ALIASES)
#include "brave/components/email_aliases/features.h"
#endif

class BraveAppMenuModelBrowserTest : public InProcessBrowserTest {
 public:
  BraveAppMenuModelBrowserTest() {
    std::vector<base::test::FeatureRef> enabled_features;
#if BUILDFLAG(ENABLE_BRAVE_VPN)
    enabled_features.push_back(skus::features::kSkusFeature);
    enabled_features.push_back(brave_vpn::features::kBraveVPN);
#endif
#if BUILDFLAG(ENABLE_AI_CHAT)
    enabled_features.push_back(ai_chat::features::kAIChat);
#endif
    scoped_feature_list_.InitWithFeatures(enabled_features, {});
  }

#if BUILDFLAG(ENABLE_BRAVE_VPN)
  void SetPurchasedUserForBraveVPN(BrowserWindowInterface* browser,
                                   bool purchased) {
    auto* service =
        brave_vpn::BraveVpnServiceFactory::GetForProfile(browser->GetProfile());
    ASSERT_TRUE(!!service);
    auto target_state = purchased
                            ? brave_vpn::mojom::PurchasedState::PURCHASED
                            : brave_vpn::mojom::PurchasedState::NOT_PURCHASED;
    service->SetPurchasedStateForTesting(skus::GetDefaultEnvironment(),
                                         target_state);
    // Call explicitely to update vpn commands status because mojo works in
    // async way.
    static_cast<chrome::BraveBrowserCommandController*>(
        chrome::BrowserCommandController::From(browser))
        ->OnPurchasedStateChanged(target_state, std::nullopt);
  }
#endif

  void RunCommandFromAppMenuModel(BrowserWindowInterface* browser,
                                  int command_id) {
    auto* browser_view = BrowserView::GetBrowserViewForBrowser(browser);
    BraveAppMenuModel model(browser_view->toolbar(), browser);
    model.Init();
    model.ExecuteCommand(command_id, /*event_flags=*/0);
  }

 private:
  base::test::ScopedFeatureList scoped_feature_list_;
};

void CheckCommandsAreDisabledInMenuModel(
    ui::SimpleMenuModel* model,
    const std::vector<int>& disabled_commands) {
  for (int id : disabled_commands) {
    EXPECT_FALSE(model->GetIndexOfCommandId(id).has_value());
  }
}

void CheckCommandsAreDisabledInMenuModel(
    BrowserWindowInterface* browser,
    const std::vector<int>& disabled_commands) {
  auto* browser_view = BrowserView::GetBrowserViewForBrowser(browser);
  BraveAppMenuModel model(browser_view->toolbar(), browser);
  model.Init();
  CheckCommandsAreDisabledInMenuModel(&model, disabled_commands);
}

void CheckCommandsAreInOrderInMenuModel(
    ui::SimpleMenuModel* model,
    const std::vector<int>& commands_in_order) {
  std::vector<size_t> commands_index;
  for (int id : commands_in_order) {
    std::optional<size_t> index = model->GetIndexOfCommandId(id);
    ASSERT_TRUE(index.has_value()) << "Missing command id " << id;
    commands_index.push_back(*index);
  }
  EXPECT_TRUE(
      std::is_sorted(std::begin(commands_index), std::end(commands_index)));
}

void CheckCommandsAreInOrderInMenuModel(
    BrowserWindowInterface* browser,
    const std::vector<int>& commands_in_order) {
  auto* browser_view = BrowserView::GetBrowserViewForBrowser(browser);
  BraveAppMenuModel model(browser_view->toolbar(), browser);
  model.Init();
  CheckCommandsAreInOrderInMenuModel(&model, commands_in_order);
}

void CheckMoreToolsCommandsAreInOrderInMenuModel(
    BrowserWindowInterface* browser,
    const std::vector<int>& more_tools_commands_in_order) {
  auto* browser_view = BrowserView::GetBrowserViewForBrowser(browser);
  BraveAppMenuModel model(browser_view->toolbar(), browser);
  model.Init();
  std::optional<size_t> more_tools_index =
      model.GetIndexOfCommandId(BraveAppMenuModel::kMoreToolsMenuPlaceholder);
  ASSERT_TRUE(more_tools_index.has_value());
  ui::SimpleMenuModel* more_tools_model = static_cast<ui::SimpleMenuModel*>(
      model.GetSubmenuModelAt(*more_tools_index));
  CheckCommandsAreInOrderInMenuModel(more_tools_model,
                                     more_tools_commands_in_order);
}

void CheckMoreToolsCommandsAreDisabledInMenuModel(
    BrowserWindowInterface* browser,
    const std::vector<int>& more_tools_disabled_commands) {
  auto* browser_view = BrowserView::GetBrowserViewForBrowser(browser);
  BraveAppMenuModel model(browser_view->toolbar(), browser);
  model.Init();
  std::optional<size_t> more_tools_index =
      model.GetIndexOfCommandId(BraveAppMenuModel::kMoreToolsMenuPlaceholder);
  ASSERT_TRUE(more_tools_index.has_value());
  ui::SimpleMenuModel* more_tools_model = static_cast<ui::SimpleMenuModel*>(
      model.GetSubmenuModelAt(*more_tools_index));
  CheckCommandsAreDisabledInMenuModel(more_tools_model,
                                      more_tools_disabled_commands);
}

void CheckHelpCommandsAreInOrderInMenuModel(
    BrowserWindowInterface* browser,
    const std::vector<int>& help_commands_in_order) {
  auto* browser_view = BrowserView::GetBrowserViewForBrowser(browser);
  BraveAppMenuModel model(browser_view->toolbar(), browser);
  model.Init();
  std::optional<size_t> help_index =
      model.GetIndexOfCommandId(BraveAppMenuModel::kHelpMenuPlaceholder);
  ASSERT_TRUE(help_index.has_value());
  ui::SimpleMenuModel* help_model =
      static_cast<ui::SimpleMenuModel*>(model.GetSubmenuModelAt(*help_index));
  CheckCommandsAreInOrderInMenuModel(help_model, help_commands_in_order);
}

IN_PROC_BROWSER_TEST_F(BraveAppMenuModelBrowserTest, CommandsExecutionTest) {
  RunCommandFromAppMenuModel(CreateIncognitoBrowser(),
                             IDC_EXTENSIONS_SUBMENU_MANAGE_EXTENSIONS);
}

// Test brave menu order test.
// Brave menu is inserted based on corresponding commands enable status.
// So, this doesn't test for each profiles(normal, private, tor and guest).
// Instead, BraveBrowserCommandControllerTest will do that.
IN_PROC_BROWSER_TEST_F(BraveAppMenuModelBrowserTest, MenuOrderTest) {
  std::vector<int> commands_in_order_for_normal_profile = {
      IDC_NEW_TAB,
      IDC_NEW_WINDOW,
      IDC_NEW_INCOGNITO_WINDOW,
#if BUILDFLAG(ENABLE_TOR)
      IDC_NEW_OFFTHERECORD_WINDOW_TOR,
#endif
#if BUILDFLAG(ENABLE_AI_CHAT)
      IDC_TOGGLE_AI_CHAT,
#endif
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
      IDC_SHOW_BRAVE_WALLET,
#endif
#if BUILDFLAG(ENABLE_BRAVE_VPN)
      IDC_SHOW_BRAVE_VPN_PANEL,
#endif
#if BUILDFLAG(ENABLE_SIDEBAR) && defined(TOOLKIT_VIEWS)
      IDC_SIDEBAR_SHOW_OPTION_MENU,
#endif
      BraveAppMenuModel::kRecentTabsMenuPlaceholder,
      BraveAppMenuModel::kBookmarksMenuPlaceholder,
      IDC_SHOW_DOWNLOADS,
      BraveAppMenuModel::kExtensionsSubmenuPlaceholder,
      IDC_CLEAR_BROWSING_DATA,
      BraveAppMenuModel::kZoomMenuPlaceholder,
      IDC_PRINT,
      BraveAppMenuModel::kFindAndEditMenuPlaceholder,
      BraveAppMenuModel::kSaveAndShareMenuPlaceholder,
      BraveAppMenuModel::kMoreToolsMenuPlaceholder,
      BraveAppMenuModel::kHelpMenuPlaceholder,
      IDC_OPTIONS,
  };

  std::vector<int> commands_disabled_for_normal_profile = {
      IDC_NEW_TOR_CONNECTION_FOR_SITE,
      BraveAppMenuModel::kSavedTabGroupsMenuPlaceholder,
  };
  ASSERT_NO_FATAL_FAILURE(CheckCommandsAreInOrderInMenuModel(
      browser(), commands_in_order_for_normal_profile));
  CheckCommandsAreDisabledInMenuModel(browser(),
                                      commands_disabled_for_normal_profile);

  // Same help menu is used for all profiles.
  std::vector<int> help_commands_in_order = {
      IDC_ABOUT,
      IDC_HELP_PAGE_VIA_MENU,
      IDC_SHOW_BRAVE_WEBCOMPAT_REPORTER,
  };
  ASSERT_NO_FATAL_FAILURE(CheckHelpCommandsAreInOrderInMenuModel(
      browser(), help_commands_in_order));

  std::vector<int> more_tools_in_order = {
      IDC_ADD_NEW_PROFILE, IDC_OPEN_GUEST_PROFILE, IDC_SHOW_BRAVE_SYNC,
      IDC_SHOW_APPS_PAGE,  IDC_DEV_TOOLS,          IDC_TASK_MANAGER_APP_MENU,
  };

  ASSERT_NO_FATAL_FAILURE(CheckMoreToolsCommandsAreInOrderInMenuModel(
      browser(), more_tools_in_order));

  auto* private_browser = CreateIncognitoBrowser();
  std::vector<int> commands_in_order_for_private_profile = {
      IDC_NEW_TAB,
      IDC_NEW_WINDOW,
      IDC_NEW_INCOGNITO_WINDOW,
#if BUILDFLAG(ENABLE_TOR)
      IDC_NEW_OFFTHERECORD_WINDOW_TOR,
#endif
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
      IDC_SHOW_BRAVE_WALLET,
#endif
#if BUILDFLAG(ENABLE_SIDEBAR) && defined(TOOLKIT_VIEWS)
      IDC_SIDEBAR_SHOW_OPTION_MENU,
#endif
      BraveAppMenuModel::kBookmarksMenuPlaceholder,
      IDC_SHOW_DOWNLOADS,
      BraveAppMenuModel::kExtensionsSubmenuPlaceholder,
      BraveAppMenuModel::kZoomMenuPlaceholder,
      IDC_PRINT,
      BraveAppMenuModel::kFindAndEditMenuPlaceholder,
      BraveAppMenuModel::kSaveAndShareMenuPlaceholder,
      BraveAppMenuModel::kMoreToolsMenuPlaceholder,
      BraveAppMenuModel::kHelpMenuPlaceholder,
      IDC_OPTIONS,
  };

  std::vector<int> commands_disabled_for_private_profile = {
      IDC_NEW_TOR_CONNECTION_FOR_SITE,
      BraveAppMenuModel::kRecentTabsMenuPlaceholder,
#if BUILDFLAG(ENABLE_BRAVE_VPN)
      IDC_SHOW_BRAVE_VPN_PANEL,
#endif
  };

  ASSERT_NO_FATAL_FAILURE(CheckCommandsAreInOrderInMenuModel(
      private_browser, commands_in_order_for_private_profile));
  CheckCommandsAreDisabledInMenuModel(private_browser,
                                      commands_disabled_for_private_profile);
  ASSERT_NO_FATAL_FAILURE(CheckHelpCommandsAreInOrderInMenuModel(
      private_browser, help_commands_in_order));

  // SHOW_APPS_PAGE isn't available in incognito
  std::erase(more_tools_in_order, IDC_SHOW_APPS_PAGE);
  ASSERT_NO_FATAL_FAILURE(CheckMoreToolsCommandsAreInOrderInMenuModel(
      private_browser, more_tools_in_order));

  ui_test_utils::BrowserCreatedObserver browser_creation_observer;
  profiles::SwitchToGuestProfile(base::DoNothing());

  BrowserWindowInterface* guest_browser = browser_creation_observer.Wait();
  DCHECK(guest_browser);
  EXPECT_TRUE(guest_browser->GetProfile()->IsGuestSession());
  std::vector<int> commands_in_order_for_guest_profile = {
      IDC_NEW_TAB,
      IDC_NEW_WINDOW,
      IDC_SHOW_DOWNLOADS,
      BraveAppMenuModel::kZoomMenuPlaceholder,
      IDC_PRINT,
      BraveAppMenuModel::kFindAndEditMenuPlaceholder,
      BraveAppMenuModel::kSaveAndShareMenuPlaceholder,
      BraveAppMenuModel::kMoreToolsMenuPlaceholder,
      BraveAppMenuModel::kHelpMenuPlaceholder,
      IDC_OPTIONS,
  };

  ASSERT_NO_FATAL_FAILURE(CheckCommandsAreInOrderInMenuModel(
      guest_browser, commands_in_order_for_guest_profile));
  std::vector<int> commands_disabled_for_guest_profile = {
      IDC_NEW_INCOGNITO_WINDOW,
#if BUILDFLAG(ENABLE_TOR)
      IDC_NEW_OFFTHERECORD_WINDOW_TOR,
#endif
      IDC_TOGGLE_AI_CHAT,
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
      IDC_SHOW_BRAVE_WALLET,
#endif
#if BUILDFLAG(ENABLE_BRAVE_VPN)
      IDC_SHOW_BRAVE_VPN_PANEL,
#endif
      BraveAppMenuModel::kRecentTabsMenuPlaceholder,
      BraveAppMenuModel::kBookmarksMenuPlaceholder,
  };

  CheckCommandsAreDisabledInMenuModel(guest_browser,
                                      commands_disabled_for_guest_profile);
  ASSERT_NO_FATAL_FAILURE(CheckHelpCommandsAreInOrderInMenuModel(
      guest_browser, help_commands_in_order));

  std::vector<int> more_tools_in_order_for_guest_profile = {
      IDC_DEV_TOOLS,
      IDC_TASK_MANAGER_APP_MENU,
  };
  ASSERT_NO_FATAL_FAILURE(CheckMoreToolsCommandsAreInOrderInMenuModel(
      guest_browser, more_tools_in_order_for_guest_profile));

  std::vector<int> more_tools_disabled_for_guest_profile = {
      IDC_ADD_NEW_PROFILE,
      IDC_OPEN_GUEST_PROFILE,
      IDC_SHOW_BRAVE_SYNC,
  };
  ASSERT_NO_FATAL_FAILURE(CheckMoreToolsCommandsAreDisabledInMenuModel(
      guest_browser, more_tools_disabled_for_guest_profile));

#if BUILDFLAG(ENABLE_TOR)
  ui_test_utils::BrowserCreatedObserver tor_browser_creation_observer;
  brave::NewOffTheRecordWindowTor(browser());
  BrowserWindowInterface* tor_browser = tor_browser_creation_observer.Wait();
  DCHECK(tor_browser);
  EXPECT_TRUE(tor_browser->GetProfile()->IsTor());
  std::vector<int> commands_in_order_for_tor_profile = {
      IDC_NEW_TAB,
      IDC_NEW_TOR_CONNECTION_FOR_SITE,
      IDC_NEW_WINDOW,
      IDC_NEW_INCOGNITO_WINDOW,
      IDC_NEW_OFFTHERECORD_WINDOW_TOR,
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
      IDC_SHOW_BRAVE_WALLET,
#endif
      BraveAppMenuModel::kBookmarksMenuPlaceholder,
      IDC_SHOW_DOWNLOADS,
      BraveAppMenuModel::kExtensionsSubmenuPlaceholder,
      BraveAppMenuModel::kZoomMenuPlaceholder,
      IDC_PRINT,
      BraveAppMenuModel::kFindAndEditMenuPlaceholder,
      BraveAppMenuModel::kSaveAndShareMenuPlaceholder,
      BraveAppMenuModel::kMoreToolsMenuPlaceholder,
      BraveAppMenuModel::kHelpMenuPlaceholder,
      IDC_OPTIONS,
  };
  std::vector<int> commands_disabled_for_tor_profile = {
      BraveAppMenuModel::kRecentTabsMenuPlaceholder,
      IDC_TOGGLE_AI_CHAT,
#if BUILDFLAG(ENABLE_BRAVE_VPN)
      IDC_SHOW_BRAVE_VPN_PANEL,
#endif
  };
  ASSERT_NO_FATAL_FAILURE(CheckCommandsAreInOrderInMenuModel(
      tor_browser, commands_in_order_for_tor_profile));
  CheckCommandsAreDisabledInMenuModel(tor_browser,
                                      commands_disabled_for_tor_profile);
  ASSERT_NO_FATAL_FAILURE(CheckHelpCommandsAreInOrderInMenuModel(
      tor_browser, help_commands_in_order));
  ASSERT_NO_FATAL_FAILURE(CheckMoreToolsCommandsAreInOrderInMenuModel(
      tor_browser, more_tools_in_order));

#endif
}

#if BUILDFLAG(ENABLE_BRAVE_VPN)
// Check vpn menu based on purchased status.
IN_PROC_BROWSER_TEST_F(BraveAppMenuModelBrowserTest, BraveVPNMenuTest) {
  std::vector<int> commands_enabled_for_non_purchased = {
      IDC_SHOW_BRAVE_VPN_PANEL,
  };
  std::vector<int> commands_disabled_for_non_purchased = {
      IDC_BRAVE_VPN_MENU,
  };

  SetPurchasedUserForBraveVPN(browser(), false);
  ASSERT_NO_FATAL_FAILURE(CheckCommandsAreInOrderInMenuModel(
      browser(), commands_enabled_for_non_purchased));
  CheckCommandsAreDisabledInMenuModel(browser(),
                                      commands_disabled_for_non_purchased);

  std::vector<int> commands_enabled_for_purchased = {
      IDC_BRAVE_VPN_MENU,
  };
  std::vector<int> commands_disabled_for_purchased = {
      IDC_SHOW_BRAVE_VPN_PANEL,
  };

  SetPurchasedUserForBraveVPN(browser(), true);
  ASSERT_NO_FATAL_FAILURE(CheckCommandsAreInOrderInMenuModel(
      browser(), commands_enabled_for_purchased));
  CheckCommandsAreDisabledInMenuModel(browser(),
                                      commands_disabled_for_purchased);
}
#endif

IN_PROC_BROWSER_TEST_F(BraveAppMenuModelBrowserTest, ShareAndSaveSubmenuTest) {
  auto* browser_view = BrowserView::GetBrowserViewForBrowser(browser());
  BraveAppMenuModel model(browser_view->toolbar(), browser());
  model.Init();

  std::optional<size_t> save_and_share_index = model.GetIndexOfCommandId(
      BraveAppMenuModel::kSaveAndShareMenuPlaceholder);
  ASSERT_TRUE(save_and_share_index.has_value());
  ui::SimpleMenuModel* save_and_share_model = static_cast<ui::SimpleMenuModel*>(
      model.GetSubmenuModelAt(*save_and_share_index));
  ASSERT_TRUE(save_and_share_model);

  // Check that the Screenshot menu item is present in the Save and Share
  // submenu after "Save Page As..." menu item.
  const auto screenshot_index =
      save_and_share_model->GetIndexOfCommandId(IDC_SHARING_HUB_SCREENSHOT);
  const auto save_page_as_index =
      save_and_share_model->GetIndexOfCommandId(IDC_SAVE_PAGE);
  ASSERT_TRUE(screenshot_index.has_value());
  ASSERT_TRUE(save_page_as_index.has_value());
  EXPECT_EQ(screenshot_index.value(), save_page_as_index.value() + 1);
}

void CheckMenuIcons(ui::MenuModel* menu,
                    int submenu_depth,
                    std::u16string path = u"") {
  for (size_t i = 0; i < menu->GetItemCount(); ++i) {
    auto command_id = menu->GetCommandIdAt(i);
    // Skip separators, headers, & commands which deliberately have no icons
    if (command_id == -1 || command_id == -2 ||
        command_id == RecentTabsSubMenuModel::
                          GetDisabledRecentlyClosedHeaderCommandId()) {
      continue;
    }

    auto label = menu->GetLabelAt(i);
    auto icon = menu->GetIconAt(i);
    EXPECT_FALSE(icon.IsEmpty())
        << "\"" << path << label << "\"" << " for Command Id: " << command_id
        << " (at index " << i << ") has no icon";

    if (auto* submenu = menu->GetSubmenuModelAt(i)) {
      if (submenu_depth > 0) {
        CheckMenuIcons(submenu, submenu_depth - 1, path + label + +u" > ");
      }
    }
  }
}

IN_PROC_BROWSER_TEST_F(BraveAppMenuModelBrowserTest, MenuItemsHaveIcons) {
  auto* browser_view = BrowserView::GetBrowserViewForBrowser(browser());
  BraveAppMenuModel model(browser_view->toolbar(), browser());
  model.Init();

  CheckMenuIcons(&model, 1);
}

// Upstream adds a Chrome Enterprise release notes link for managed browsers on
// Linux; Brave removes it.
IN_PROC_BROWSER_TEST_F(BraveAppMenuModelBrowserTest,
                       NoEnterpriseReleaseNotesWhenManaged) {
  policy::ScopedManagementServiceOverrideForTesting profile_management(
      policy::ManagementServiceFactory::GetForProfile(browser()->GetProfile()),
      policy::EnterpriseManagementAuthority::CLOUD_DOMAIN);

  auto* browser_view = BrowserView::GetBrowserViewForBrowser(browser());
  BraveAppMenuModel model(browser_view->toolbar(), browser());
  model.Init();

  EXPECT_TRUE(model.GetIndexOfCommandId(IDC_SHOW_MANAGEMENT_PAGE).has_value());
  EXPECT_FALSE(model.GetIndexOfCommandId(IDC_CHROME_ENTERPRISE_RELEASE_NOTES)
                   .has_value());
}

#if BUILDFLAG(ENABLE_EMAIL_ALIASES)
struct EmailAliasesMenuTestCase {
  bool email_aliases_enabled;
  bool brave_account_enabled;
};

class BraveAppMenuModelBrowserTestForEmailAliases
    : public InProcessBrowserTest,
      public testing::WithParamInterface<EmailAliasesMenuTestCase> {
 public:
  BraveAppMenuModelBrowserTestForEmailAliases() {
    scoped_feature_list_.InitWithFeatureStates(
        {{email_aliases::features::kEmailAliases,
          GetParam().email_aliases_enabled},
         {brave_account::features::BraveAccountFeatureForTesting(),
          GetParam().brave_account_enabled}});
  }

 private:
  base::test::ScopedFeatureList scoped_feature_list_;
};

IN_PROC_BROWSER_TEST_P(BraveAppMenuModelBrowserTestForEmailAliases,
                       EmailAliasesMenuInsertion) {
  auto* browser_view = BrowserView::GetBrowserViewForBrowser(browser());
  BraveAppMenuModel model(browser_view->toolbar(), browser());
  model.Init();

  std::optional<size_t> autofill_index = model.GetIndexOfCommandId(
      BraveAppMenuModel::kPasswordsAndAutofillMenuPlaceholder);
  ASSERT_TRUE(autofill_index.has_value());
  ui::SimpleMenuModel* autofill_menu_model = static_cast<ui::SimpleMenuModel*>(
      model.GetSubmenuModelAt(*autofill_index));
  ASSERT_TRUE(autofill_menu_model);

  bool present =
      autofill_menu_model->GetIndexOfCommandId(IDC_SHOW_EMAIL_ALIASES)
          .has_value();
  EXPECT_EQ(GetParam().email_aliases_enabled, present);
}

INSTANTIATE_TEST_SUITE_P(
    All,
    BraveAppMenuModelBrowserTestForEmailAliases,
    testing::Values(EmailAliasesMenuTestCase{.email_aliases_enabled = false,
                                             .brave_account_enabled = true},
                    EmailAliasesMenuTestCase{.email_aliases_enabled = true,
                                             .brave_account_enabled = true},
                    EmailAliasesMenuTestCase{.email_aliases_enabled = false,
                                             .brave_account_enabled = false}));
#endif  // BUILDFLAG(ENABLE_EMAIL_ALIASES)
