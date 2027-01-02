/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/webui/brave_wallet/wallet_cross_site_test_base.h"

#include <utility>

#include "base/functional/callback.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/tab_list/tab_list_interface.h"
#include "chrome/test/base/chrome_test_utils.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/test_navigation_observer.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/default_handlers.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/origin.h"

namespace brave_wallet {

WalletCrossSiteTestBase::WalletCrossSiteTestBase() = default;
WalletCrossSiteTestBase::~WalletCrossSiteTestBase() = default;

void WalletCrossSiteTestBase::SetUpOnMainThread() {
  PlatformBrowserTest::SetUpOnMainThread();
  constexpr char kExplorerHost[] = "a.test";
  host_resolver()->AddRule("*", "127.0.0.1");
  https_server_.SetCertHostnames({kExplorerHost});
  net::test_server::RegisterDefaultHandlers(&https_server_);
  ASSERT_TRUE(https_server_.Start());

  explorer_url_ =
      https_server_.GetURL(kExplorerHost, "/echoheader?Cookie&Sec-Fetch-Site");
  ASSERT_TRUE(content::SetCookie(GetProfile(), explorer_url_,
                                 "strict=1; SameSite=Strict; Secure"));
  ASSERT_TRUE(content::SetCookie(GetProfile(), explorer_url_,
                                 "lax=1; SameSite=Lax; Secure"));
}

content::WebContents* WalletCrossSiteTestBase::active_contents() {
  return chrome_test_utils::GetActiveWebContents(this);
}

void WalletCrossSiteTestBase::OpenAndExpectCrossSite(
    content::WebContents* source,
    base::OnceClosure open) {
  const url::Origin initiator =
      source->GetPrimaryMainFrame()->GetLastCommittedOrigin();
  const auto* previous_tab = active_contents();
  const int tab_count = GetTabListInterface()->GetTabCount();
  content::TestNavigationObserver navigation(explorer_url_);
  // Android can reuse a pre-created WebContents for the new tab.
  navigation.WatchExistingWebContents();
  navigation.StartWatchingNewWebContents();
  std::move(open).Run();
  navigation.Wait();
  ASSERT_TRUE(navigation.last_navigation_succeeded());
  EXPECT_EQ(initiator, navigation.last_initiator_origin());
  EXPECT_EQ(tab_count + 1, GetTabListInterface()->GetTabCount());

  content::WebContents* new_tab = active_contents();
  ASSERT_TRUE(new_tab);
  ASSERT_NE(previous_tab, new_tab);
  ASSERT_EQ(explorer_url_, new_tab->GetLastCommittedURL());
  auto* entry = new_tab->GetController().GetLastCommittedEntry();
  ASSERT_TRUE(entry);
  EXPECT_TRUE(entry->GetReferrer().url.is_empty());

  // /echoheader returns one line per header. Only the Lax cookie should arrive.
  EXPECT_EQ("lax=1\ncross-site",
            content::EvalJs(new_tab, "document.body.textContent"));
}

}  // namespace brave_wallet
