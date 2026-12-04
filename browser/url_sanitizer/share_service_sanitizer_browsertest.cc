/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <string>
#include <utility>
#include <vector>

#include "base/command_line.h"
#include "base/feature_list.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/path_service.h"
#include "base/run_loop.h"
#include "base/strings/string_util.h"
#include "base/test/scoped_feature_list.h"
#include "brave/browser/brave_browser_features.h"
#include "brave/browser/url_sanitizer/url_sanitizer_service_factory.h"
#include "brave/components/constants/brave_paths.h"
#include "brave/components/url_sanitizer/core/browser/url_sanitizer_service.h"
#include "build/build_config.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/content_mock_cert_verifier.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "services/network/public/cpp/network_switches.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

#if BUILDFLAG(IS_MAC)
#include "base/files/file_path.h"
#include "chrome/browser/webshare/mac/sharing_service_operation.h"
#include "third_party/blink/public/mojom/webshare/webshare.mojom.h"
#endif

namespace {

// Rules matching youtu.be / youtube.com watch URLs, stripping the tracking
// parameters below. Mirrors the clipboard clean-link test so both JS surfaces
// share one policy.
constexpr char kYoutubeRules[] = R"json(
    [{
        "include": [
            "*://youtu.be/*",
            "*://*.youtube.com/watch?*"
        ],
        "exclude": [ ],
        "params": [
            "si"
        ]
    }]
  )json";

// Grants the URL-sanitizer JS permission to youtube.com pages only.
constexpr char kYoutubePermissions[] = R"json(
    {
      "js_api": [ "*://*.youtube.com/*" ]
    }
  )json";

// Shares `url` via navigator.share() and resolves to a readable status so the
// test can assert the call itself succeeded before inspecting the forwarded
// URL. EvalJs supplies the transient user activation share() requires.
constexpr char kShareScript[] = R"js(
    (async () => {
      try {
        await navigator.share({url: '$1'});
        return 'share succeeded';
      } catch (error) {
        return `share failed: ${error}`;
      }
    })();
  )js";

}  // namespace

// Exercises the Web Share clean-link hook end-to-end: navigator.share() hands a
// page-supplied URL to ShareServiceImpl::Share, which (via the chromium_src
// shadow) runs it through brave::SanitizeURLForJsApi before forwarding it to
// the platform share operation. The platform test callbacks below hand us that
// final URL so we can assert whether it was sanitized.
class ShareServiceSanitizerBrowserTestBase : public InProcessBrowserTest {
 public:
  explicit ShareServiceSanitizerBrowserTestBase(bool enable_feature) {
    if (enable_feature) {
      feature_list_.InitAndEnableFeature(features::kBraveCopyCleanLinkFromJs);
    } else {
      feature_list_.InitAndDisableFeature(features::kBraveCopyCleanLinkFromJs);
    }
  }

  void SetUp() override {
    ASSERT_TRUE(https_server_.InitializeAndListen());
    InProcessBrowserTest::SetUp();
  }

  void SetUpCommandLine(base::CommandLine* command_line) override {
    InProcessBrowserTest::SetUpCommandLine(command_line);
    mock_cert_verifier_.SetUpCommandLine(command_line);
    command_line->AppendSwitchASCII(
        network::switches::kHostResolverRules,
        "MAP * " + https_server_.host_port_pair().ToString());
  }

  void SetUpInProcessBrowserTestFixture() override {
    InProcessBrowserTest::SetUpInProcessBrowserTestFixture();
    mock_cert_verifier_.SetUpInProcessBrowserTestFixture();
  }

  void TearDownInProcessBrowserTestFixture() override {
    mock_cert_verifier_.TearDownInProcessBrowserTestFixture();
    InProcessBrowserTest::TearDownInProcessBrowserTestFixture();
  }

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    https_server_.ServeFilesFromDirectory(
        base::PathService::CheckedGet(brave::DIR_TEST_DATA));
    https_server_.StartAcceptingConnections();
    host_resolver()->AddRule("*", "127.0.0.1");
    mock_cert_verifier_.mock_cert_verifier()->set_default_result(net::OK);

#if BUILDFLAG(IS_MAC)
    webshare::SharingServiceOperation::SetSharePickerCallbackForTesting(
        base::BindRepeating(&ShareServiceSanitizerBrowserTestBase::OnMacShare,
                            base::Unretained(this)));
#endif
  }

  brave::URLSanitizerService* GetSanitizer() {
    return brave::URLSanitizerServiceFactory::GetForBrowserContext(
        browser()->GetProfile());
  }

  void SetSanitizerRules(const std::string& matchers,
                         const std::string& permissions) {
    base::RunLoop loop;
    GetSanitizer()->SetInitializationCallbackForTesting(loop.QuitClosure());
    brave::URLSanitizerComponentInstaller::RawConfig config;
    config.matchers = matchers;
    config.permissions = permissions;
    auto* component_installer =
        static_cast<brave::URLSanitizerComponentInstaller::Observer*>(
            GetSanitizer());
    component_installer->OnConfigReady(config);
    loop.Run();
  }

  // Shares `input_url` from the active page and asserts the URL the platform
  // share operation ultimately received equals `expected_url`.
  void ShareAndExpectForwardedURL(
      const std::string& input_url,
      const std::string& expected_url,
      const base::Location& location = base::Location::Current()) {
    SCOPED_TRACE(location.ToString());
    last_shared_url_.clear();
    auto* web_contents = browser()->tab_strip_model()->GetActiveWebContents();
    const std::string script =
        base::ReplaceStringPlaceholders(kShareScript, {input_url}, nullptr);
    EXPECT_EQ("share succeeded", content::EvalJs(web_contents, script));
    EXPECT_EQ(expected_url, last_shared_url_);
  }

  void RunTest() {
    SetSanitizerRules(kYoutubeRules, kYoutubePermissions);

    const std::string tracking_url = "https://youtu.be/B?si=oLb865I64uJlLRJX";
    const std::string sanitized_url = "https://youtu.be/B";
    const bool should_sanitize =
        base::FeatureList::IsEnabled(features::kBraveCopyCleanLinkFromJs);

    // The page holds the URL-sanitizer JS permission, so the shared URL is
    // cleaned when (and only when) the feature is enabled.
    ASSERT_TRUE(ui_test_utils::NavigateToURL(
        browser(), GURL("https://www.youtube.com/url_sanitizer/js_api.html")));
    ShareAndExpectForwardedURL(tracking_url,
                               should_sanitize ? sanitized_url : tracking_url);

    // A page without the JS permission is never sanitized, regardless of the
    // feature state.
    ASSERT_TRUE(ui_test_utils::NavigateToURL(
        browser(),
        GURL("https://no_permission.com/url_sanitizer/js_api.html")));
    ShareAndExpectForwardedURL(tracking_url, tracking_url);
  }

 private:
#if BUILDFLAG(IS_MAC)
  void OnMacShare(content::WebContents* web_contents,
                  const std::vector<base::FilePath>& file_paths,
                  const std::string& text,
                  const std::string& title,
                  const GURL& url,
                  blink::mojom::ShareService::ShareCallback close_callback) {
    last_shared_url_ = url.spec();
    std::move(close_callback).Run(blink::mojom::ShareError::OK);
  }
#endif

  base::test::ScopedFeatureList feature_list_;
  content::ContentMockCertVerifier mock_cert_verifier_;
  net::EmbeddedTestServer https_server_{net::EmbeddedTestServer::TYPE_HTTPS};
  std::string last_shared_url_;
};

// Separate fixtures with distinct names so the enabled/disabled variants never
// run in parallel against the same profile-wide feature state.
class EnabledShareServiceSanitizerBrowserTest
    : public ShareServiceSanitizerBrowserTestBase {
 public:
  EnabledShareServiceSanitizerBrowserTest()
      : ShareServiceSanitizerBrowserTestBase(/*enable_feature=*/true) {}
};

class DisabledShareServiceSanitizerBrowserTest
    : public ShareServiceSanitizerBrowserTestBase {
 public:
  DisabledShareServiceSanitizerBrowserTest()
      : ShareServiceSanitizerBrowserTestBase(/*enable_feature=*/false) {}
};

IN_PROC_BROWSER_TEST_F(EnabledShareServiceSanitizerBrowserTest, ShareUrl) {
  RunTest();
}

IN_PROC_BROWSER_TEST_F(DisabledShareServiceSanitizerBrowserTest, ShareUrl) {
  RunTest();
}
