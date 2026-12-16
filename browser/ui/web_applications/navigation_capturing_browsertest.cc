// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "base/feature_list.h"
#include "chrome/browser/ui/web_applications/test/web_app_navigation_browsertest.h"
#include "chrome/browser/web_applications/web_app_provider.h"
#include "chrome/browser/web_applications/web_app_registrar.h"
#include "content/public/common/content_features.h"
#include "content/public/test/browser_test.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

// Brave ships `kPwaNavigationCapturing` off on desktop, so installed apps must
// not capture links clicked in tabs.
class BraveNavigationCapturingBrowserTest
    : public web_app::WebAppNavigationBrowserTest {};

IN_PROC_BROWSER_TEST_F(BraveNavigationCapturingBrowserTest,
                       InScopeLinkClickStaysInTab) {
  ASSERT_FALSE(base::FeatureList::IsEnabled(features::kPwaNavigationCapturing));

  InstallTestWebApp();
  EXPECT_FALSE(web_app::WebAppProvider::GetForWebApps(profile())
                   ->registrar_unsafe()
                   .CapturesLinksInScope(test_web_app_id()));

  NavigateToLaunchingPage(browser());
  const GURL in_scope_url =
      embedded_https_test_server().GetURL(GetAppUrlHost(), GetInScopeUrlPath());
  EXPECT_TRUE(
      ExpectLinkClickNotCapturedIntoAppBrowser(browser(), in_scope_url));
}
