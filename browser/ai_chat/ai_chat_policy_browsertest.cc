/* Copyright (c) 2024 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <algorithm>

#include "base/test/scoped_feature_list.h"
#include "brave/app/brave_command_ids.h"
#include "brave/browser/ui/browser_commands.h"
#include "brave/components/ai_chat/core/browser/utils.h"
#include "brave/components/ai_chat/core/common/features.h"
#include "brave/components/ai_chat/core/common/pref_names.h"
#include "brave/components/constants/webui_url_constants.h"
#include "brave/components/sidebar/buildflags/buildflags.h"
#include "brave/components/speedreader/common/buildflags/buildflags.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/renderer_context_menu/render_view_context_menu_test_util.h"
#include "chrome/browser/ui/browser_command_controller.h"
#include "chrome/browser/ui/browser_window.h"
#include "chrome/browser/ui/location_bar/location_bar.h"
#include "chrome/browser/ui/omnibox/omnibox_controller.h"
#include "chrome/browser/ui/omnibox/omnibox_view.h"
#include "chrome/browser/ui/side_panel/side_panel_registry.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/omnibox/browser/autocomplete_controller.h"
#include "components/policy/core/browser/browser_policy_connector.h"
#include "components/policy/core/common/mock_configuration_policy_provider.h"
#include "components/policy/core/common/policy_map.h"
#include "components/policy/policy_constants.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/url_constants.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "third_party/abseil-cpp/absl/strings/str_format.h"

#if BUILDFLAG(ENABLE_SIDEBAR)
#include "brave/browser/ui/sidebar/sidebar_controller.h"
#include "brave/browser/ui/sidebar/sidebar_model.h"
#include "brave/components/sidebar/browser/sidebar_item.h"
#endif  // BUILDFLAG(ENABLE_SIDEBAR)

namespace policy {

class AIChatPolicyTest : public InProcessBrowserTest,
                         public ::testing::WithParamInterface<bool> {
 public:
  AIChatPolicyTest() {
    // Disable the global side panel feature so the AI Chat side panel entry
    // is registered on the tab's SidePanelRegistry (the non-global path) for
    // TabSidePanelRegistry below.
    feature_list_.InitWithFeatures(
        /*enabled_features=*/{ai_chat::features::kAIChat},
        /*disabled_features=*/
        {ai_chat::features::kAIChatGlobalSidePanelEverywhere});
  }
  ~AIChatPolicyTest() override = default;

  void SetUpInProcessBrowserTestFixture() override {
    InProcessBrowserTest::SetUpInProcessBrowserTestFixture();
    EXPECT_CALL(provider_, IsInitializationComplete(testing::_))
        .WillRepeatedly(testing::Return(true));
    BrowserPolicyConnector::SetPolicyProviderForTesting(&provider_);
    PolicyMap policies;
    policies.Set(key::kBraveAIChatEnabled, POLICY_LEVEL_MANDATORY,
                 POLICY_SCOPE_USER, POLICY_SOURCE_PLATFORM,
                 base::Value(IsAIChatEnabledTest()), nullptr);
    provider_.UpdateChromePolicy(policies);
  }

  bool IsAIChatEnabledTest() { return GetParam(); }

  content::WebContents* web_contents() const {
    return browser()->tab_strip_model()->GetActiveWebContents();
  }

  Profile* profile() { return browser()->GetProfile(); }

  PrefService* prefs() { return profile()->GetPrefs(); }

#if BUILDFLAG(ENABLE_SIDEBAR)
  sidebar::SidebarModel* sidebar_model() const {
    return sidebar::SidebarController::From(browser())->model();
  }
#endif  // BUILDFLAG(ENABLE_SIDEBAR)

  AutocompleteController* GetAutocompleteController() {
    return BrowserWindow::FromBrowser(browser())
        ->GetLocationBar()
        ->GetOmniboxController()
        ->autocomplete_controller();
  }

 protected:
  base::test::ScopedFeatureList feature_list_;

 private:
  MockConfigurationPolicyProvider provider_;
};

class AIChatPolicyTestFeatureDisabled : public AIChatPolicyTest {
 public:
  AIChatPolicyTestFeatureDisabled() = default;
  ~AIChatPolicyTestFeatureDisabled() override = default;

  void SetUpInProcessBrowserTestFixture() override {
    AIChatPolicyTest::SetUpInProcessBrowserTestFixture();
    feature_list_.Reset();
    feature_list_.InitAndDisableFeature(ai_chat::features::kAIChat);
  }
};

// Testing AIChatEnabled by policy with AIChat feature disabled.
IN_PROC_BROWSER_TEST_P(AIChatPolicyTestFeatureDisabled, IsAIChatEnabled) {
  ASSERT_TRUE(prefs()->FindPreference(ai_chat::prefs::kEnabledByPolicy));
  ASSERT_TRUE(prefs()->IsManagedPreference(ai_chat::prefs::kEnabledByPolicy));
  EXPECT_FALSE(ai_chat::IsAIChatEnabled(prefs()));
}

// Testing AIChatEnabled by policy with AIChat feature enabled.
IN_PROC_BROWSER_TEST_P(AIChatPolicyTest, IsAIChatEnabled) {
  ASSERT_TRUE(prefs()->FindPreference(ai_chat::prefs::kEnabledByPolicy));
  ASSERT_TRUE(prefs()->IsManagedPreference(ai_chat::prefs::kEnabledByPolicy));
  if (IsAIChatEnabledTest()) {
    EXPECT_TRUE(prefs()->GetBoolean(ai_chat::prefs::kEnabledByPolicy));
    EXPECT_TRUE(ai_chat::IsAIChatEnabled(prefs()));
  } else {
    EXPECT_FALSE(prefs()->GetBoolean(ai_chat::prefs::kEnabledByPolicy));
    EXPECT_FALSE(ai_chat::IsAIChatEnabled(prefs()));
  }
}

#if BUILDFLAG(ENABLE_SIDEBAR)
// Testing if AIChat item exists in sidebar.
IN_PROC_BROWSER_TEST_P(AIChatPolicyTest, SidebarCheck) {
  bool is_in_sidebar = std::ranges::any_of(
      sidebar_model()->GetAllSidebarItems(), [](const auto& item) {
        return item.built_in_item_type ==
               sidebar::SidebarItem::BuiltInItemType::kChatUI;
      });
  if (IsAIChatEnabledTest()) {
    EXPECT_TRUE(is_in_sidebar);
  } else {
    EXPECT_FALSE(is_in_sidebar);
  }
}
#endif  // BUILDFLAG(ENABLE_SIDEBAR)

// Testing if we insert LeoProvider
IN_PROC_BROWSER_TEST_P(AIChatPolicyTest, Autocomplete) {
  auto* autocomplete_controller = GetAutocompleteController();
  const auto& providers = autocomplete_controller->providers();
  bool is_in_providers =
      std::ranges::any_of(providers, [](const auto& provider) {
        return provider->type() == AutocompleteProvider::Type::kBraveLeo;
      });
  if (IsAIChatEnabledTest()) {
    EXPECT_TRUE(is_in_providers);
  } else {
    EXPECT_FALSE(is_in_providers);
  }
}

IN_PROC_BROWSER_TEST_P(AIChatPolicyTest, ContextMenu) {
  content::ContextMenuParams params;
  params.is_editable = false;
  params.page_url = GURL("http://test.page/");
  params.selection_text = u"brave";
  TestRenderViewContextMenu menu(*web_contents()->GetPrimaryMainFrame(),
                                 params);
  menu.Init();
  std::optional<size_t> ai_chat_index =
      menu.menu_model().GetIndexOfCommandId(IDC_AI_CHAT_CONTEXT_LEO_TOOLS);
  if (IsAIChatEnabledTest()) {
    EXPECT_TRUE(ai_chat_index.has_value());
  } else {
    EXPECT_FALSE(ai_chat_index.has_value());
  }
}

// Verifies the tab-scoped (non-global) SidePanelRegistry has the AI Chat entry.
// The fixture disables kAIChatGlobalSidePanelEverywhere so the entry is
// registered per-tab rather than as a browser-global entry.
IN_PROC_BROWSER_TEST_P(AIChatPolicyTest, TabSidePanelRegistry) {
  auto* registry = SidePanelRegistry::From(browser()->GetActiveTabInterface());
  ASSERT_TRUE(registry);
  auto* entry = registry->GetEntryForKey(
      SidePanelEntry::Key(SidePanelEntry::Id::kChatUI));
  if (IsAIChatEnabledTest()) {
    EXPECT_TRUE(entry);
  } else {
    EXPECT_FALSE(entry);
  }
}

#if BUILDFLAG(ENABLE_SPEEDREADER)
IN_PROC_BROWSER_TEST_P(AIChatPolicyTest, SpeedreaderToolbar) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GURL(base::StrCat({content::kChromeUIScheme, "://",
                                    kSpeedreaderPanelHost}))));
  auto result =
      content::EvalJs(web_contents(), "loadTimeData.data_.aiChatFeatureEnabled")
          .ExtractBool();
  if (IsAIChatEnabledTest()) {
    EXPECT_EQ(result, true);
  } else {
    EXPECT_EQ(result, false);
  }
}
#endif  // BUILDFLAG(ENABLE_SPEEDREADER)

IN_PROC_BROWSER_TEST_P(AIChatPolicyTest, Command) {
  chrome::BrowserCommandController* command_controller =
      chrome::BrowserCommandController::From(browser());
  EXPECT_EQ(command_controller->IsCommandEnabled(IDC_TOGGLE_AI_CHAT),
            IsAIChatEnabledTest());
}

INSTANTIATE_TEST_SUITE_P(
    All,
    AIChatPolicyTest,
    ::testing::Bool(),
    [](const testing::TestParamInfo<AIChatPolicyTest::ParamType>& info) {
      return absl::StrFormat("AIChat_%sByPolicy",
                             info.param ? "Enabled" : "NotEnabled");
    });

INSTANTIATE_TEST_SUITE_P(
    All,
    AIChatPolicyTestFeatureDisabled,
    ::testing::Bool(),
    [](const testing::TestParamInfo<AIChatPolicyTest::ParamType>& info) {
      return absl::StrFormat("AIChat_%sByPolicy",
                             info.param ? "Enabled" : "NotEnabled");
    });

}  // namespace policy
