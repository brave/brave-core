/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/webui/settings/brave_tor_handler.h"

#include <memory>
#include <string>
#include <string_view>

#include "base/values.h"
#include "brave/components/tor/pref_names.h"
#include "chrome/browser/browser_process.h"
#include "chrome/test/base/testing_profile.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_task_environment.h"
#include "content/public/test/test_web_ui.h"
#include "testing/gtest/include/gtest/gtest.h"

class BraveTorHandlerUnitTest : public testing::Test {
 public:
  BraveTorHandlerUnitTest() {
    profile_ = TestingProfile::Builder().Build();
    web_contents_ = content::WebContents::Create(
        content::WebContents::CreateParams(profile_.get()));
    test_web_ui_.set_web_contents(web_contents_.get());

    handler_ = std::make_unique<BraveTorHandler>();
    handler_->set_web_ui(&test_web_ui_);
    handler_->RegisterMessages();
  }

  ~BraveTorHandlerUnitTest() override {
    // The handler doesn't own the TestWebUI; unbind it before it goes.
    handler_->set_web_ui(nullptr);
    handler_.reset();
  }

 protected:
  // Sends what the settings page sends on "Apply changes", and returns
  // whether the page's promise resolved.
  bool SetCustomProxy(std::string_view address, int port) {
    base::ListValue args;
    args.Append("callback-id");
    args.Append(base::DictValue().Set("address", address).Set("port", port));
    test_web_ui_.HandleReceivedMessage("brave_tor.setCustomProxy", args);

    const content::TestWebUI::CallData& call_data =
        *test_web_ui_.call_data().back();
    EXPECT_EQ("cr.webUIResponse", call_data.function_name());
    EXPECT_EQ("callback-id", call_data.arg1()->GetString());
    return call_data.arg2()->GetBool();
  }

  PrefService* local_state() { return g_browser_process->local_state(); }

 private:
  content::BrowserTaskEnvironment task_environment_;
  std::unique_ptr<TestingProfile> profile_;
  std::unique_ptr<content::WebContents> web_contents_;
  content::TestWebUI test_web_ui_;
  std::unique_ptr<BraveTorHandler> handler_;
};

TEST_F(BraveTorHandlerUnitTest, StoresLocalProxy) {
  EXPECT_TRUE(SetCustomProxy("192.168.1.2", 9050));
  EXPECT_EQ("192.168.1.2",
            local_state()->GetString(tor::prefs::kCustomProxyAddress));
  EXPECT_EQ(9050, local_state()->GetInteger(tor::prefs::kCustomProxyPort));
}

// Both can be typed into the settings page; neither may be stored.
TEST_F(BraveTorHandlerUnitTest, RejectsUnusableProxy) {
  struct {
    const char* name;
    const char* address;
    int port;
  } constexpr kCases[] = {
      {"PublicAddress", "8.8.8.8", 9050},
      {"PortTooLarge", "192.168.1.2", 65536},
  };
  for (const auto& test_case : kCases) {
    SCOPED_TRACE(test_case.name);
    EXPECT_FALSE(SetCustomProxy(test_case.address, test_case.port));
    EXPECT_TRUE(
        local_state()->GetString(tor::prefs::kCustomProxyAddress).empty());
  }
}

// Turning the setting off sends an empty address, which goes back to the
// bundled Tor.
TEST_F(BraveTorHandlerUnitTest, EmptyAddressClearsProxy) {
  ASSERT_TRUE(SetCustomProxy("192.168.1.2", 9050));
  EXPECT_TRUE(SetCustomProxy("", 0));
  EXPECT_TRUE(
      local_state()->GetString(tor::prefs::kCustomProxyAddress).empty());
  EXPECT_EQ(0, local_state()->GetInteger(tor::prefs::kCustomProxyPort));
}
