/* Copyright (c) 2024 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <algorithm>

#include "base/notreached.h"
#include "base/test/scoped_feature_list.h"
#include "brave/browser/ui/browser_commands.h"
#include "brave/components/ai_chat/core/common/features.h"
#include "brave/components/constants/webui_url_constants.h"
#include "brave/components/sidebar/buildflags/buildflags.h"
#include "brave/components/speedreader/common/buildflags/buildflags.h"
#include "brave/components/tor/buildflags/buildflags.h"
#include "chrome/browser/profiles/profile_window.h"
#include "chrome/browser/renderer_context_menu/render_view_context_menu_test_util.h"
#include "chrome/browser/ui/browser_window.h"
#include "chrome/browser/ui/location_bar/location_bar.h"
#include "chrome/browser/ui/omnibox/omnibox_controller.h"
#include "chrome/browser/ui/omnibox/omnibox_view.h"
#include "chrome/browser/ui/side_panel/side_panel_registry.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/omnibox/browser/autocomplete_controller.h"
#include "content/public/common/url_constants.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "testing/gtest/include/gtest/gtest.h"

#if BUILDFLAG(ENABLE_SIDEBAR)
#include "brave/browser/ui/sidebar/sidebar_controller.h"
#include "brave/browser/ui/sidebar/sidebar_model.h"
#include "brave/components/sidebar/browser/sidebar_item.h"
#endif  // BUILDFLAG(ENABLE_SIDEBAR)

namespace {

enum class ProfileType {
  kRegular,
  kGuest,
  kPrivate,
#if BUILDFLAG(ENABLE_TOR)
  kTor
#endif
};

const char* GetProfileTypeString(ProfileType type) {
  switch (type) {
    case ProfileType::kRegular:
      return "Regular";
    case ProfileType::kGuest:
      return "Guest";
    case ProfileType::kPrivate:
      return "Private";
#if BUILDFLAG(ENABLE_TOR)
    case ProfileType::kTor:
      return "Tor";
#endif
  }
  NOTREACHED();
}
}  // namespace

// Tests that confirm AI Chat and related features are only enabled in
// the expected profiles.
class AIChatProfilesEnabledTest
    : public InProcessBrowserTest,
      public ::testing::WithParamInterface<ProfileType> {
 public:
  AIChatProfilesEnabledTest() {
    // Pin kAIChat on. Disable the global side panel feature so the AI Chat
    // side panel entry is registered on the tab's SidePanelRegistry (the
    // non-global path) for TabSidePanelRegistry below.
    scoped_feature_list_.InitWithFeatures(
        /*enabled_features=*/{ai_chat::features::kAIChat},
        /*disabled_features=*/
        {ai_chat::features::kAIChatGlobalSidePanelEverywhere});
  }
  ~AIChatProfilesEnabledTest() override = default;

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    browser_ = CreateBrowser();
    ASSERT_TRUE(browser_);
  }

  BrowserWindowInterface* CreateBrowser() {
    switch (GetParam()) {
      case ProfileType::kRegular:
        return browser();
      case ProfileType::kGuest:
        profiles::SwitchToGuestProfile();
        return ui_test_utils::WaitForBrowserToOpen();
        ;
      case ProfileType::kPrivate:
        return CreateIncognitoBrowser();
#if BUILDFLAG(ENABLE_TOR)
      case ProfileType::kTor: {
        ui_test_utils::BrowserCreatedObserver browser_created_observer;
        brave::NewOffTheRecordWindowTor(browser());
        return browser_created_observer.Wait();
      }
#endif
    }
    NOTREACHED();
  }

  bool IsAIChatEnabled() { return GetParam() == ProfileType::kRegular; }

  content::WebContents* web_contents() const {
    return browser_->tab_strip_model()->GetActiveWebContents();
  }

 protected:
  raw_ptr<BrowserWindowInterface, DanglingUntriaged> browser_ = nullptr;

 private:
  base::test::ScopedFeatureList scoped_feature_list_;
};

#if BUILDFLAG(ENABLE_SIDEBAR)
IN_PROC_BROWSER_TEST_P(AIChatProfilesEnabledTest, SidebarCheck) {
  auto* sidebar_model = sidebar::SidebarController::From(browser_)->model();

  bool is_in_sidebar = std::ranges::any_of(
      sidebar_model->GetAllSidebarItems(), [](const auto& item) {
        return item.built_in_item_type ==
               sidebar::SidebarItem::BuiltInItemType::kChatUI;
      });
  if (IsAIChatEnabled()) {
    EXPECT_TRUE(is_in_sidebar);
  } else {
    EXPECT_FALSE(is_in_sidebar);
  }
}
#endif  // BUILDFLAG(ENABLE_SIDEBAR)

IN_PROC_BROWSER_TEST_P(AIChatProfilesEnabledTest, Autocomplete) {
  auto* autocomplete_controller = BrowserWindow::FromBrowser(browser_)
                                      ->GetLocationBar()
                                      ->GetOmniboxController()
                                      ->autocomplete_controller();
  const auto& providers = autocomplete_controller->providers();
  bool is_in_providers =
      std::ranges::any_of(providers, [](const auto& provider) {
        return provider->type() == AutocompleteProvider::Type::kBraveLeo;
      });
  if (IsAIChatEnabled()) {
    EXPECT_TRUE(is_in_providers);
  } else {
    EXPECT_FALSE(is_in_providers);
  }
}

IN_PROC_BROWSER_TEST_P(AIChatProfilesEnabledTest, ContextMenu) {
  content::ContextMenuParams params;
  params.is_editable = false;
  params.page_url = GURL("http://test.page/");
  params.selection_text = u"brave";
  TestRenderViewContextMenu menu(*web_contents()->GetPrimaryMainFrame(),
                                 params);
  menu.Init();
  std::optional<size_t> ai_chat_index =
      menu.menu_model().GetIndexOfCommandId(IDC_AI_CHAT_CONTEXT_LEO_TOOLS);
  if (IsAIChatEnabled()) {
    EXPECT_TRUE(ai_chat_index.has_value());
  } else {
    EXPECT_FALSE(ai_chat_index.has_value());
  }
}

// Verifies the tab-scoped (non-global) SidePanelRegistry has the AI Chat entry.
// The fixture disables kAIChatGlobalSidePanelEverywhere so the entry is
// registered per-tab rather than as a browser-global entry.
IN_PROC_BROWSER_TEST_P(AIChatProfilesEnabledTest, TabSidePanelRegistry) {
  auto* registry = SidePanelRegistry::From(browser_->GetActiveTabInterface());
  ASSERT_TRUE(registry);
  auto* entry = registry->GetEntryForKey(
      SidePanelEntry::Key(SidePanelEntry::Id::kChatUI));
  if (IsAIChatEnabled()) {
    EXPECT_TRUE(entry);
  } else {
    EXPECT_FALSE(entry);
  }
}

#if BUILDFLAG(ENABLE_SPEEDREADER)
IN_PROC_BROWSER_TEST_P(AIChatProfilesEnabledTest, SpeedreaderToolbar) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser_, GURL(base::StrCat({content::kChromeUIScheme, "://",
                                   kSpeedreaderPanelHost}))));
  auto result =
      content::EvalJs(web_contents(), "loadTimeData.data_.aiChatFeatureEnabled")
          .ExtractBool();
  if (IsAIChatEnabled()) {
    EXPECT_EQ(result, true);
  } else {
    EXPECT_EQ(result, false);
  }
}
#endif  // BUILDFLAG(ENABLE_SPEEDREADER)

INSTANTIATE_TEST_SUITE_P(
    All,
    AIChatProfilesEnabledTest,
    testing::ValuesIn({ProfileType::kRegular, ProfileType::kGuest,
                       ProfileType::kPrivate
#if BUILDFLAG(ENABLE_TOR)
                       ,
                       ProfileType::kTor
#endif
    }),
    [](const testing::TestParamInfo<AIChatProfilesEnabledTest::ParamType>&
           info) { return GetProfileTypeString(info.param); });
