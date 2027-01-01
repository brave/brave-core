/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/toolbar/brave_location_bar_model_delegate.h"

#include "base/test/scoped_feature_list.h"
#include "brave/browser/brave_shields/brave_shields_settings_service_factory.h"
#include "brave/browser/brave_shields/brave_shields_tab_helper.h"
#include "brave/browser/ui/page_info/features.h"
#include "brave/components/brave_shields/core/browser/brave_shields_settings_service.h"
#include "brave/components/vector_icons/vector_icons.h"
#include "chrome/browser/ui/browser_location_bar_model_delegate.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/test/browser_test.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"

using security_state::SecurityLevel;

class MockBraveLocationBarModelDelegate
    : public BrowserLocationBarModelDelegate {
 public:
  using BrowserLocationBarModelDelegate::BrowserLocationBarModelDelegate;
  ~MockBraveLocationBarModelDelegate() override = default;

  security_state::SecurityLevel GetSecurityLevel() const override {
    if (security_level_) {
      return *security_level_;
    }
    return BrowserLocationBarModelDelegate::GetSecurityLevel();
  }

  void SetSecurityLevel(SecurityLevel level) { security_level_ = level; }

 private:
  std::optional<SecurityLevel> security_level_;
};

class BraveLocationBarModelDelegateBrowserTest : public InProcessBrowserTest {
 public:
  BraveLocationBarModelDelegateBrowserTest()
      : BraveLocationBarModelDelegateBrowserTest(
            /*shields_in_page_info=*/false) {}

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();

    host_resolver()->AddRule("*", "127.0.0.1");
    ASSERT_TRUE(embedded_https_test_server().Start());
    ASSERT_TRUE(embedded_test_server()->Start());

    delegate_ = std::make_unique<MockBraveLocationBarModelDelegate>(
        browser()->tab_strip_model());
  }

  void TearDownOnMainThread() override {
    delegate_.reset();
    InProcessBrowserTest::TearDownOnMainThread();
  }

  void NavigateToHTTPS() {
    GURL https_url =
        embedded_https_test_server().GetURL("example.com", "/simple.html");
    ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), https_url));
  }

  void NavigateToHTTP() {
    GURL http_url =
        embedded_test_server()->GetURL("example.com", "/simple.html");
    ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), http_url));
  }

  content::WebContents* GetActiveWebContents() {
    return browser()->tab_strip_model()->GetActiveWebContents();
  }

  brave_shields::BraveShieldsTabHelper* GetShieldsHelper() {
    return brave_shields::BraveShieldsTabHelper::From(
        tabs::TabInterface::MaybeGetFromContents(GetActiveWebContents()));
  }

 protected:
  explicit BraveLocationBarModelDelegateBrowserTest(bool shields_in_page_info) {
    feature_list_.InitWithFeatureState(
        page_info::features::kShowBraveShieldsInPageInfo, shields_in_page_info);
  }

  base::test::ScopedFeatureList feature_list_;
  std::unique_ptr<MockBraveLocationBarModelDelegate> delegate_;
};

IN_PROC_BROWSER_TEST_F(BraveLocationBarModelDelegateBrowserTest,
                       ReturnsNullForNonSecurePage) {
  NavigateToHTTP();
  const gfx::VectorIcon* icon = delegate_->GetVectorIconOverride();
  EXPECT_EQ(icon, nullptr);
}

IN_PROC_BROWSER_TEST_F(BraveLocationBarModelDelegateBrowserTest,
                       ReturnsTuneIconForSecurePage) {
  NavigateToHTTPS();
  EXPECT_EQ(delegate_->GetSecurityLevel(), SecurityLevel::SECURE);
  const gfx::VectorIcon* icon = delegate_->GetVectorIconOverride();
  EXPECT_EQ(icon, &kLeoTuneSmallIcon);
}

IN_PROC_BROWSER_TEST_F(BraveLocationBarModelDelegateBrowserTest,
                       ReturnsNullForNonSecureHttpsPage) {
  NavigateToHTTPS();

  delegate_->SetSecurityLevel(SecurityLevel::NONE);
  EXPECT_EQ(delegate_->GetVectorIconOverride(), nullptr);

  delegate_->SetSecurityLevel(SecurityLevel::DANGEROUS);
  EXPECT_EQ(delegate_->GetVectorIconOverride(), nullptr);

  delegate_->SetSecurityLevel(SecurityLevel::WARNING);
  EXPECT_EQ(delegate_->GetVectorIconOverride(), nullptr);
}

class BraveLocationBarModelDelegateShieldsBrowserTest
    : public BraveLocationBarModelDelegateBrowserTest {
 public:
  BraveLocationBarModelDelegateShieldsBrowserTest()
      : BraveLocationBarModelDelegateBrowserTest(
            /*shields_in_page_info=*/true) {}

  ~BraveLocationBarModelDelegateShieldsBrowserTest() override = default;
};

IN_PROC_BROWSER_TEST_F(BraveLocationBarModelDelegateShieldsBrowserTest,
                       ReturnsShieldDoneIconWhenShieldsEnabled) {
  NavigateToHTTPS();

  auto* shields_helper = GetShieldsHelper();
  ASSERT_TRUE(shields_helper);
  auto* shields_settings =
      BraveShieldsSettingsServiceFactory::GetForProfile(browser()->profile());
  ASSERT_TRUE(shields_settings);
  EXPECT_TRUE(shields_settings->IsBraveShieldsEnabled(
      shields_helper->GetCurrentSiteURL()));

  const gfx::VectorIcon* icon = delegate_->GetVectorIconOverride();
  EXPECT_EQ(icon, &kLeoShieldDoneIcon);
}

IN_PROC_BROWSER_TEST_F(BraveLocationBarModelDelegateShieldsBrowserTest,
                       ReturnsShieldDisabledIconWhenShieldsDisabled) {
  NavigateToHTTPS();

  auto* shields_helper = GetShieldsHelper();
  ASSERT_TRUE(shields_helper);

  shields_helper->SetBraveShieldsEnabled(false);
  auto* shields_settings =
      BraveShieldsSettingsServiceFactory::GetForProfile(browser()->profile());
  ASSERT_TRUE(shields_settings);
  EXPECT_FALSE(shields_settings->IsBraveShieldsEnabled(
      shields_helper->GetCurrentSiteURL()));

  const gfx::VectorIcon* icon = delegate_->GetVectorIconOverride();
  EXPECT_EQ(icon, &kLeoShieldDisableFilledIcon);
}
