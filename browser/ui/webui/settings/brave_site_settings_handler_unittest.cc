/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/webui/settings/brave_site_settings_handler.h"

#include <memory>
#include <string>

#include "base/values.h"
#include "brave/components/brave_shields/core/common/brave_shield_utils.h"
#include "brave/components/psst/buildflags/buildflags.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/ui/webui/settings/site_settings_helper.h"
#include "chrome/test/base/testing_browser_process.h"
#include "chrome/test/base/testing_profile.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "components/grit/brave_components_strings.h"
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_task_environment.h"
#include "content/public/test/test_web_ui.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/l10n/l10n_util.h"

namespace settings {

namespace {

constexpr char kIsValidKey[] = "isValid";
constexpr char kReasonKey[] = "reason";

base::DictValue GetResponsePayload(bool valid, const std::string& message) {
  base::DictValue value;
  value.Set(kIsValidKey, base::Value(valid));
  value.Set(kReasonKey, base::Value(message));
  return value;
}
}  // namespace

class BraveSiteSettingsHandlerTest : public testing::Test {
 public:
  BraveSiteSettingsHandlerTest() = default;
  ~BraveSiteSettingsHandlerTest() override = default;

  void SetUp() override {
    TestingBrowserProcess::GetGlobal()->SetUpGlobalFeaturesForTesting(
        /*profile_manager=*/false);
    TestingProfile::Builder builder;

    profile_ = builder.Build();
    web_contents_ = content::WebContents::Create(
        content::WebContents::CreateParams(profile_.get()));

    test_web_ui_.set_web_contents(web_contents_.get());

    handler_ = std::make_unique<BraveSiteSettingsHandler>(profile_.get());
    handler_->set_web_ui_for_testing(&test_web_ui_);
    handler_->RegisterMessages();
  }

  void TearDown() override {
    testing::Test::TearDown();
    // The test handler unusually owns its own TestWebUI, so we make sure to
    // unbind it from the base class before the derived class is destroyed.
    handler_->set_web_ui_for_testing(nullptr);
    handler_.reset();

    web_contents_.reset();
    profile_.reset();

    TestingBrowserProcess::GetGlobal()->TearDownGlobalFeaturesForTesting();
  }
  content::TestWebUI* web_ui() { return &test_web_ui_; }
  PrefService* prefs() { return profile_->GetPrefs(); }

  void HandleIsPatternValidForType(const base::ListValue& args) {
    handler_->HandleIsPatternValidForType(args);
  }
  bool IsPatternValidForBraveContentType(ContentSettingsType content_type,
                                         const std::string& pattern_string) {
    return handler_->IsPatternValidForBraveContentType(content_type,
                                                       pattern_string);
  }

  void RemoveNonModelData(const std::vector<url::Origin>& origins) {
    handler_->RemoveNonModelData(origins);
  }

  HostContentSettingsMap* settings_map() {
    return HostContentSettingsMapFactory::GetForProfile(profile_.get());
  }

 private:
  std::unique_ptr<BraveSiteSettingsHandler> handler_;
  content::BrowserTaskEnvironment browser_task_environment;
  std::unique_ptr<TestingProfile> profile_;
  std::unique_ptr<content::WebContents> web_contents_;
  content::TestWebUI test_web_ui_;
};

TEST_F(BraveSiteSettingsHandlerTest, InValidShieldsType) {
  base::ListValue args;
  args.Append(base::Value("id"));
  args.Append(base::Value("[*.]brave.com"));
  args.Append(base::Value(site_settings::ContentSettingsTypeToGroupName(
      ContentSettingsType::BRAVE_SHIELDS)));
  HandleIsPatternValidForType(args);
  const auto& data = web_ui()->call_data()[0];
  ASSERT_TRUE(data->arg3()->is_dict());
  EXPECT_EQ(*data->arg3(),
            GetResponsePayload(
                false,
                l10n_util::GetStringUTF8(IDS_BRAVE_SHIELDS_NOT_VALID_ADDRESS)));
}

TEST_F(BraveSiteSettingsHandlerTest, ValidShieldsType) {
  base::ListValue args;
  args.Append(base::Value("id"));
  args.Append(base::Value("brave.com"));
  args.Append(base::Value(site_settings::ContentSettingsTypeToGroupName(
      ContentSettingsType::BRAVE_SHIELDS)));
  HandleIsPatternValidForType(args);
  const auto& data = web_ui()->call_data()[0];
  ASSERT_TRUE(data->arg3()->is_dict());
  EXPECT_EQ(*data->arg3(), GetResponsePayload(true, std::string()));
}

TEST_F(BraveSiteSettingsHandlerTest, ValidNonShieldsType) {
  base::ListValue args;
  args.Append(base::Value("id"));
  args.Append(base::Value("[*.]brave.com"));
  args.Append(base::Value(site_settings::ContentSettingsTypeToGroupName(
      ContentSettingsType::COOKIES)));
  HandleIsPatternValidForType(args);
  const auto& data = web_ui()->call_data()[0];
  ASSERT_TRUE(data->arg3()->is_dict());
  EXPECT_EQ(*data->arg3(), GetResponsePayload(true, std::string()));
}

TEST_F(BraveSiteSettingsHandlerTest, IsPatternValidForBraveContentType) {
  EXPECT_FALSE(IsPatternValidForBraveContentType(
      ContentSettingsType::BRAVE_SHIELDS, "*.*"));
  EXPECT_FALSE(IsPatternValidForBraveContentType(
      ContentSettingsType::BRAVE_SHIELDS, "*"));
  EXPECT_FALSE(IsPatternValidForBraveContentType(
      ContentSettingsType::BRAVE_SHIELDS, "*://nytimes.com"));
  EXPECT_FALSE(IsPatternValidForBraveContentType(
      ContentSettingsType::BRAVE_SHIELDS, "*.com"));
  EXPECT_FALSE(IsPatternValidForBraveContentType(
      ContentSettingsType::BRAVE_SHIELDS, "brave[.*]"));
  EXPECT_FALSE(IsPatternValidForBraveContentType(
      ContentSettingsType::BRAVE_SHIELDS, "[*.]nytimes.com"));
  EXPECT_TRUE(IsPatternValidForBraveContentType(
      ContentSettingsType::BRAVE_SHIELDS, "nytimes.com"));
  EXPECT_TRUE(IsPatternValidForBraveContentType(
      ContentSettingsType::BRAVE_SHIELDS, "www.nytimes.com"));
  EXPECT_TRUE(IsPatternValidForBraveContentType(
      ContentSettingsType::BRAVE_SHIELDS, "https://www.nytimes.com"));
  EXPECT_TRUE(IsPatternValidForBraveContentType(ContentSettingsType::COOKIES,
                                                "[*.].nytimes.com"));
}

#if BUILDFLAG(ENABLE_PSST)
TEST_F(BraveSiteSettingsHandlerTest, RemoveNonModelDataClearsPsstSettings) {
  const GURL kRemoved("https://brave.com");
  const GURL kKept("https://nytimes.com");

  for (const auto& url : {kRemoved, kKept}) {
    settings_map()->SetWebsiteSettingDefaultScope(
        url, url, ContentSettingsType::BRAVE_PSST,
        base::Value(base::DictValue().Set("infobar_shown_counter", 1)));
  }

  RemoveNonModelData({url::Origin::Create(kRemoved)});

  EXPECT_FALSE(settings_map()
                   ->GetWebsiteSetting(kRemoved, kRemoved,
                                       ContentSettingsType::BRAVE_PSST)
                   .is_dict());
  EXPECT_TRUE(settings_map()
                  ->GetWebsiteSetting(kKept, kKept,
                                      ContentSettingsType::BRAVE_PSST)
                  .is_dict());
}
#endif  // BUILDFLAG(ENABLE_PSST)
}  // namespace settings
