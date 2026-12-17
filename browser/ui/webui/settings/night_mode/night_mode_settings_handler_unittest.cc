// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ui/webui/settings/night_mode/night_mode_settings_handler.h"

#include <optional>
#include <string>
#include <vector>

#include "base/test/test_future.h"
#include "brave/browser/night_mode/night_mode_utils.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/test/base/testing_profile.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "content/public/test/browser_task_environment.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace night_mode {

namespace {

class TestNightModeSettingsUI : public mojom::NightModeSettingsUI {
 public:
  mojo::PendingRemote<mojom::NightModeSettingsUI> BindAndGetRemote() {
    return receiver_.BindNewPipeAndPassRemote();
  }

  std::vector<std::string> WaitForExcludedSites() {
    return excluded_sites_.Take();
  }

  // mojom::NightModeSettingsUI:
  void OnExcludedSitesChanged(const std::vector<std::string>& hosts) override {
    excluded_sites_.SetValue(hosts);
  }

 private:
  mojo::Receiver<mojom::NightModeSettingsUI> receiver_{this};
  base::test::TestFuture<std::vector<std::string>> excluded_sites_;
};

}  // namespace

class NightModeSettingsHandlerTest : public testing::Test {
 protected:
  void SetUp() override { handler_.BindUI(ui_.BindAndGetRemote()); }

  HostContentSettingsMap& map() {
    return *HostContentSettingsMapFactory::GetForProfile(&profile_);
  }

  std::vector<std::string> GetExcludedSites() {
    base::test::TestFuture<const std::vector<std::string>&> future;
    handler_.GetExcludedSites(future.GetCallback());
    return future.Take();
  }

  std::optional<std::string> ValidateSite(const std::string& input) {
    base::test::TestFuture<const std::optional<std::string>&> future;
    handler_.ValidateSite(input, future.GetCallback());
    return future.Take();
  }

  content::BrowserTaskEnvironment task_environment_;
  TestingProfile profile_;
  NightModeSettingsHandler handler_{map()};
  TestNightModeSettingsUI ui_;
};

TEST_F(NightModeSettingsHandlerTest, ValidateSite) {
  EXPECT_EQ(ValidateSite("https://mail.example.com/inbox?x=1"),
            "mail.example.com");
  EXPECT_EQ(ValidateSite("example.com"), "example.com");
  EXPECT_EQ(ValidateSite("chrome://settings"), std::nullopt);
  EXPECT_EQ(ValidateSite(""), std::nullopt);
}

TEST_F(NightModeSettingsHandlerTest, AddAndRemoveExcludedSites) {
  EXPECT_TRUE(GetExcludedSites().empty());

  handler_.AddExcludedSite("https://mail.example.com/inbox");
  EXPECT_EQ(ui_.WaitForExcludedSites(),
            std::vector<std::string>{"mail.example.com"});
  EXPECT_EQ(GetExcludedSites(), std::vector<std::string>{"mail.example.com"});
  EXPECT_TRUE(IsExcludedForURL(map(), GURL("https://mail.example.com/")));

  handler_.RemoveExcludedSite("mail.example.com");
  EXPECT_TRUE(ui_.WaitForExcludedSites().empty());
  EXPECT_TRUE(GetExcludedSites().empty());
}

TEST_F(NightModeSettingsHandlerTest, IgnoresSitesThatCantBeExcluded) {
  handler_.AddExcludedSite("chrome://settings");
  EXPECT_TRUE(GetExcludedSites().empty());
}

// The UI follows exclusions changed outside Settings.
TEST_F(NightModeSettingsHandlerTest, NotifiesExternalChanges) {
  SetExcludedForURL(map(), GURL("https://example.com/"), true);
  EXPECT_EQ(ui_.WaitForExcludedSites(),
            std::vector<std::string>{"example.com"});
}

}  // namespace night_mode
