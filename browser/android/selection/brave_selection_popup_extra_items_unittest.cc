/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <cstddef>
#include <memory>

#include "base/test/scoped_feature_list.h"
#include "brave/browser/brave_browser_features.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/android/selection/chrome_selection_dropdown_menu_delegate.h"
#include "chrome/browser/flags/android/chrome_feature_list.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/common/pref_names.h"
#include "chrome/test/base/chrome_render_view_host_test_harness.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/context_menu_params.h"
#include "content/public/common/content_features.h"
#include "extensions/buildflags/buildflags.h"
#include "printing/buildflags/buildflags.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/models/menu_model.h"
#include "ui/base/mojom/menu_source_type.mojom-shared.h"
#include "url/gurl.h"

namespace {

constexpr char kTestUrl[] = "https://example.com/";

constexpr ui::mojom::MenuSourceType kTouchSources[] = {
    ui::mojom::MenuSourceType::kTouch,
    ui::mojom::MenuSourceType::kLongPress,
    ui::mojom::MenuSourceType::kTouchHandle,
};

bool ContainsCommand(const ui::MenuModel& model, int command_id) {
  for (size_t i = 0; i < model.GetItemCount(); ++i) {
    if (model.GetCommandIdAt(i) == command_id) {
      return true;
    }
  }
  return false;
}

content::ContextMenuParams CreateParams(ui::mojom::MenuSourceType source) {
  content::ContextMenuParams params;
  params.selection_text = u"hello";
  params.is_editable = false;
  params.page_url = GURL(kTestUrl);
  params.frame_url = GURL(kTestUrl);
  params.source_type = source;
  return params;
}

}  // namespace

namespace android {

class BraveChromeSelectionDropdownMenuDelegateTest
    : public ChromeRenderViewHostTestHarness {
 public:
  BraveChromeSelectionDropdownMenuDelegateTest() {
    scoped_feature_list_.InitWithFeatures({chrome::android::kPrintSelectionMenu,
                                           features::kAndroidDevToolsFrontend},
                                          {});
  }

  void SetUp() override {
    ChromeRenderViewHostTestHarness::SetUp();
    NavigateAndCommit(GURL(kTestUrl));
    profile()->GetPrefs()->SetBoolean(prefs::kPrintingEnabled, true);
  }

  std::unique_ptr<ui::MenuModel> GetExtraItems(
      ui::mojom::MenuSourceType source) {
    return delegate_.GetSelectionPopupExtraItems(*main_rfh(),
                                                 CreateParams(source));
  }

  void ExpectUpstreamItems(ui::mojom::MenuSourceType source) {
    std::unique_ptr<ui::MenuModel> model = GetExtraItems(source);
    ASSERT_TRUE(model);
#if BUILDFLAG(ENABLE_PRINTING)
    EXPECT_TRUE(ContainsCommand(*model, IDC_PRINT));
#endif
    EXPECT_TRUE(ContainsCommand(*model, IDC_CONTENT_CONTEXT_INSPECTELEMENT));
  }

 private:
  base::test::ScopedFeatureList scoped_feature_list_;
  ChromeSelectionDropdownMenuDelegate delegate_;
};

TEST_F(BraveChromeSelectionDropdownMenuDelegateTest,
       TouchHasNoItemsWhenExtensionsDisabled) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndDisableFeature(features::kBraveAndroidExtensions);
  for (auto source : kTouchSources) {
    SCOPED_TRACE(testing::Message() << "source: " << source);
    EXPECT_FALSE(GetExtraItems(source));
  }
}

#if BUILDFLAG(ENABLE_EXTENSIONS_CORE)
TEST_F(BraveChromeSelectionDropdownMenuDelegateTest,
       TouchHasOnlyExtensionItemsWhenExtensionsEnabled) {
  base::test::ScopedFeatureList feature_list(features::kBraveAndroidExtensions);
  for (auto source : kTouchSources) {
    SCOPED_TRACE(testing::Message() << "source: " << source);
    std::unique_ptr<ui::MenuModel> model = GetExtraItems(source);
    ASSERT_TRUE(model);
    EXPECT_FALSE(ContainsCommand(*model, IDC_PRINT));
    EXPECT_FALSE(ContainsCommand(*model, IDC_CONTENT_CONTEXT_INSPECTELEMENT));
  }
}
#endif  // BUILDFLAG(ENABLE_EXTENSIONS_CORE)

TEST_F(BraveChromeSelectionDropdownMenuDelegateTest,
       MouseKeyboardAndNoneKeepUpstreamItems) {
  base::test::ScopedFeatureList feature_list(features::kBraveAndroidExtensions);
  ExpectUpstreamItems(ui::mojom::MenuSourceType::kMouse);
  ExpectUpstreamItems(ui::mojom::MenuSourceType::kKeyboard);
  ExpectUpstreamItems(ui::mojom::MenuSourceType::kNone);
}

}  // namespace android
