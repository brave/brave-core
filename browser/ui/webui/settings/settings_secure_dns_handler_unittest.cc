/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "chrome/browser/ui/webui/settings/settings_secure_dns_handler.h"

#include "brave/components/brave_vpn/common/buildflags/buildflags.h"
#include "build/build_config.h"
#include "chrome/browser/net/secure_dns_config.h"
#include "chrome/browser/net/stub_resolver_config_reader.h"
#include "chrome/browser/net/system_network_context_manager.h"
#include "chrome/common/pref_names.h"
#include "chrome/test/base/testing_browser_process.h"
#include "components/prefs/pref_service.h"
#include "content/public/test/browser_task_environment.h"
#include "testing/gtest/include/gtest/gtest.h"

#if !BUILDFLAG(IS_CHROMEOS)

namespace settings {

namespace {

class FakeStubResolverConfigReader : public StubResolverConfigReader {
 public:
  explicit FakeStubResolverConfigReader(PrefService* local_state)
      : StubResolverConfigReader(local_state,
                                 /*set_up_pref_defaults=*/false) {}

  bool ShouldDisableDohForManaged() override { return false; }
  bool ShouldDisableDohForParentalControls() override { return false; }
};

}  // namespace

class SecureDnsHandlerProviderOptionsTest : public testing::Test {
 public:
  SecureDnsHandlerProviderOptionsTest() : reader_(local_state()) {
    SystemNetworkContextManager::set_stub_resolver_config_reader_for_testing(
        &reader_);
  }

  ~SecureDnsHandlerProviderOptionsTest() override {
    SystemNetworkContextManager::set_stub_resolver_config_reader_for_testing(
        nullptr);
  }

  PrefService* local_state() {
    return TestingBrowserProcess::GetGlobal()->local_state();
  }

 private:
  content::BrowserTaskEnvironment task_environment_;
  FakeStubResolverConfigReader reader_;
};

TEST_F(SecureDnsHandlerProviderOptionsTest, ShownWhenSecure) {
  local_state()->SetString(prefs::kDnsOverHttpsMode,
                           SecureDnsConfig::kModeSecure);
  EXPECT_TRUE(SecureDnsHandler::ShouldShowProviderOptions());
}

TEST_F(SecureDnsHandlerProviderOptionsTest, HiddenWhenOff) {
  local_state()->SetString(prefs::kDnsOverHttpsMode, SecureDnsConfig::kModeOff);
  EXPECT_FALSE(SecureDnsHandler::ShouldShowProviderOptions());
}

#if BUILDFLAG(IS_WIN) && BUILDFLAG(ENABLE_BRAVE_VPN)
// While Brave VPN is connected we lock the secure DNS setting, so the provider
// options must stay hidden: choosing a provider would stop us from applying the
// VPN's DoH config.
TEST_F(SecureDnsHandlerProviderOptionsTest, HiddenWhileVpnLocksDns) {
  local_state()->SetString(prefs::kBraveVpnDnsConfig,
                           "https://vpn-dns.example/dns-query");
  local_state()->SetString(prefs::kDnsOverHttpsMode,
                           SecureDnsConfig::kModeAutomatic);

  EXPECT_EQ(SecureDnsConfig::ManagementMode::kDisabledManaged,
            SystemNetworkContextManager::GetStubResolverConfigReader()
                ->GetSecureDnsConfiguration(
                    /*force_check_parental_controls_for_automatic_mode=*/true)
                .management_mode());
  EXPECT_FALSE(SecureDnsHandler::ShouldShowProviderOptions());
}
#endif  // BUILDFLAG(IS_WIN) && BUILDFLAG(ENABLE_BRAVE_VPN)

}  // namespace settings

#endif  // !BUILDFLAG(IS_CHROMEOS)
