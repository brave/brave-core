// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/ios/browser/ui/webui/brave_web_ui_controller_factory.h"

#include <memory>
#include <string_view>

#include "base/memory/raw_ptr.h"
#include "base/test/scoped_feature_list.h"
#include "brave/components/brave_recap/common/features.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "ios/chrome/browser/shared/model/profile/test/test_profile_ios.h"
#include "ios/chrome/browser/shared/model/profile/test/test_profile_manager_ios.h"
#include "ios/chrome/test/ios_chrome_scoped_testing_local_state.h"
#include "ios/web/public/test/fakes/fake_web_state.h"
#include "ios/web/public/test/web_task_environment.h"
#include "ios/web/public/webui/web_ui_ios.h"
#include "ios/web/public/webui/web_ui_ios_controller.h"
#include "ios/web/public/webui/web_ui_ios_message_handler.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "testing/platform_test.h"
#include "url/gurl.h"

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
#include "brave/components/brave_wallet/common/web_ui_constants.h"
#endif

namespace {

constexpr char kRecapUrl[] = "chrome://recap/";

class FakeWebUIIOS : public web::WebUIIOS {
 public:
  explicit FakeWebUIIOS(web::WebState* web_state) : web_state_(web_state) {}

  web::WebState* GetWebState() const override { return web_state_; }
  web::WebUIIOSController* GetController() const override { return nullptr; }
  void SetController(
      std::unique_ptr<web::WebUIIOSController> controller) override {}
  void AddMessageHandler(
      std::unique_ptr<web::WebUIIOSMessageHandler> handler) override {}
  void RegisterMessageCallback(std::string_view message,
                               MessageCallback callback) override {}
  void ProcessWebUIIOSMessage(const GURL& source_url,
                              std::string_view message,
                              const base::ListValue& args) override {}
  void CallJavascriptFunction(std::string_view function_name,
                              base::span<const base::ValueView> args) override {
  }
  void ResolveJavascriptCallback(const base::ValueView callback_id,
                                 const base::ValueView response) override {}
  void RejectJavascriptCallback(const base::ValueView callback_id,
                                const base::ValueView response) override {}
  void FireWebUIListenerSpan(
      base::span<const base::ValueView> values) override {}

 private:
  raw_ptr<web::WebState> web_state_;
};

}  // namespace

class BraveWebUIControllerFactoryBraveRecapTest : public PlatformTest {
 public:
  BraveWebUIControllerFactoryBraveRecapTest() {
    profile_ =
        profile_manager_.AddProfileWithBuilder(TestProfileIOS::Builder());
  }

 protected:
  BraveWebUIControllerFactory* factory() {
    return BraveWebUIControllerFactory::GetInstance();
  }

  std::unique_ptr<web::WebUIIOSController> CreateController(
      ProfileIOS* profile,
      const GURL& url = GURL(kRecapUrl)) {
    web::FakeWebState web_state;
    web_state.SetBrowserState(profile);
    FakeWebUIIOS web_ui(&web_state);
    return factory()->CreateWebUIIOSControllerForURL(&web_ui, url);
  }

  web::WebTaskEnvironment task_environment_;
  IOSChromeScopedTestingLocalState scoped_testing_local_state_;
  TestProfileManagerIOS profile_manager_;
  raw_ptr<TestProfileIOS> profile_ = nullptr;
};

TEST_F(BraveWebUIControllerFactoryBraveRecapTest, PageUnavailableWhenDisabled) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndDisableFeature(brave_recap::features::kBraveRecap);
  EXPECT_NE(0, factory()->GetErrorCodeForWebUIURL(GURL(kRecapUrl)));
  EXPECT_FALSE(CreateController(profile_));
}

TEST_F(BraveWebUIControllerFactoryBraveRecapTest, PageAvailableWhenEnabled) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeature(brave_recap::features::kBraveRecap);
  EXPECT_EQ(0, factory()->GetErrorCodeForWebUIURL(GURL(kRecapUrl)));
  EXPECT_TRUE(CreateController(profile_));
}

TEST_F(BraveWebUIControllerFactoryBraveRecapTest,
       UnavailableInOffTheRecordProfile) {
  base::test::ScopedFeatureList feature_list;
  feature_list.InitAndEnableFeature(brave_recap::features::kBraveRecap);
  EXPECT_FALSE(CreateController(profile_->GetOffTheRecordProfile()));
}

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
using BraveWebUIControllerFactoryWalletTest =
    BraveWebUIControllerFactoryBraveRecapTest;

// The wallet page is regular-profile only.
TEST_F(BraveWebUIControllerFactoryWalletTest,
       PageUnavailableInOffTheRecordProfile) {
  EXPECT_FALSE(CreateController(profile_->GetOffTheRecordProfile(),
                                GURL(kBraveUIWalletPageURL)));
}
#endif
