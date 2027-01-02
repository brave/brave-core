/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/base64.h"
#include "base/functional/bind.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/test/scoped_feature_list.h"
#include "brave/browser/brave_browser_process.h"
#include "brave/browser/brave_shields/ad_block_service_browsertest.h"
#include "brave/components/brave_shields/core/browser/ad_block_service.h"
#include "brave/components/brave_shields/core/browser/content_hash_list.h"
#include "brave/components/brave_shields/core/common/features.h"
#include "brave/components/brave_shields/core/common/pref_names.h"
#include "chrome/browser/profiles/profile.h"
#include "components/metrics/content/subprocess_metrics_provider.h"
#include "components/prefs/pref_service.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "crypto/hash.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "net/test/embedded_test_server/http_request.h"
#include "net/test/embedded_test_server/http_response.h"
#include "url/gurl.h"

namespace {

// A renamed copy of a listed tracker script.
constexpr char kListedScriptPath[] = "/GT7h68ox.js";
constexpr char kUnlistedScriptPath[] = "/unlisted.js";
constexpr char kCanonicalPath[] = "/tracker/fp.js";
// Where the tracker is usually served from, e.g. www.google-analytics.com.
constexpr char kCanonicalHostPath[] = "cdn.tracker.com/tracker/fp.js";
// Like Brave's stub rules for well-known trackers.
constexpr char kHostAnchoredRedirectRule[] =
    "||tracker.com/tracker/fp.js$script,redirect=carb-stub.js";

// Same size, so the unlisted body is hashed rather than skipped on size.
constexpr char kListedScript[] = "window.carbResult = 'original';";
constexpr char kUnlistedScript[] = "window.carbResult = 'unlisted';";
constexpr char kStubScript[] = "window.carbResult = 'stub';";

constexpr char kResultHistogram[] = "Brave.Shields.ContentHash.Result";

// Mirrors ContentHashResult in content_hash_body_handler.cc.
enum class ContentHashResult {
  kAllowed = 1,
  kBlocked = 2,
  kReplaced = 3,
};

// Resolves to the value the script set, or "error" if it failed to load.
constexpr char kLoadScript[] = R"(
  new Promise(resolve => {
    const script = document.createElement('script');
    script.src = $1;
    script.onload = () => resolve(String(window.carbResult));
    script.onerror = () => resolve('error');
    document.head.appendChild(script);
  }))";

std::unique_ptr<net::test_server::HttpResponse> HandleScriptRequest(
    const net::test_server::HttpRequest& request) {
  const GURL url = request.GetURL();
  const std::string_view path = url.path();
  std::string_view body;
  if (path == kListedScriptPath) {
    body = kListedScript;
  } else if (path == kUnlistedScriptPath) {
    body = kUnlistedScript;
  } else {
    return nullptr;
  }
  auto response = std::make_unique<net::test_server::BasicHttpResponse>();
  response->set_content_type("text/javascript");
  response->set_content(body);
  return response;
}

}  // namespace

class ContentHashBlockingTestBase : public AdBlockServiceTest {
 public:
  void SetUpOnMainThread() override {
    // Must be registered before the base class starts the server.
    embedded_test_server()->RegisterRequestHandler(
        base::BindRepeating(&HandleScriptRequest));
    AdBlockServiceTest::SetUpOnMainThread();
    // The base fixture defaults to aggressive; standard is the product default.
    DisableAggressiveMode();
  }

  void PreRunTestOnMainThread() override {
    AdBlockServiceTest::PreRunTestOnMainThread();
    // Otherwise CARB fails open and every case below would trivially run.
    ASSERT_TRUE(
        g_brave_browser_process->ad_block_service()->IsDefaultEngineLoaded());
  }

 protected:
  // Must happen before navigating: renderers read the list's max size from
  // DynamicParams and the per-frame gate at commit.
  void LoadContentHashList() {
    LoadContentHashList({{kListedScript, kCanonicalPath}});
  }

  // Pairs of (body, canonical path).
  void LoadContentHashList(
      const std::vector<std::pair<std::string_view, std::string_view>>&
          entries) {
    std::string list;
    for (const auto& [body, canonical_path] : entries) {
      base::StrAppend(&list, {base::HexEncode(crypto::hash::Sha256(body)), ",",
                              base::NumberToString(body.size()), ",",
                              canonical_path, "\n"});
    }
    brave_shields::ContentHashList::GetInstance()->Load(list);
  }

  GURL PageURL() {
    return embedded_test_server()->GetURL("a.com", "/simple.html");
  }

  content::EvalJsResult LoadScript(std::string_view host,
                                   std::string_view path) {
    return content::EvalJs(
        web_contents(),
        content::JsReplace(kLoadScript,
                           embedded_test_server()->GetURL(host, path)));
  }

  uint64_t AdsBlocked() {
    return profile()->GetPrefs()->GetUint64(brave_shields::prefs::kAdsBlocked);
  }

  // `std::nullopt` means the renderer never held the script.
  void ExpectContentHashResult(std::optional<ContentHashResult> result) {
    // Recorded in the renderer before the script's load/error event.
    content::FetchHistogramsFromChildProcesses();
    metrics::SubprocessMetricsProvider::MergeHistogramDeltasForTesting();
    if (!result) {
      histogram_tester_.ExpectTotalCount(kResultHistogram, 0);
      return;
    }
    histogram_tester_.ExpectUniqueSample(kResultHistogram, *result, 1);
  }
};

class ContentHashBlockingTest : public ContentHashBlockingTestBase {
 private:
  base::test::ScopedFeatureList feature_list_{
      brave_shields::features::kBraveAdblockContentHashBlocking};
};

IN_PROC_BROWSER_TEST_F(ContentHashBlockingTest, ReplacedByRedirectRule) {
  UpdateAdBlockResources(
      base::StrCat({R"([{"name": "carb-stub.js", "aliases": [],
            "kind": {"mime": "application/javascript"}, "content": ")",
                    base::Base64Encode(kStubScript), R"("}])"}));
  UpdateAdBlockInstanceWithRules(
      base::StrCat({kCanonicalPath, "$script,redirect=carb-stub.js"}));
  LoadContentHashList();
  NavigateToURL(PageURL());

  EXPECT_EQ("stub", LoadScript("b.com", kListedScriptPath));
  EXPECT_EQ(1ULL, AdsBlocked());
  ExpectContentHashResult(ContentHashResult::kReplaced);
}

IN_PROC_BROWSER_TEST_F(ContentHashBlockingTest, BlockedByBlockingRule) {
  UpdateAdBlockInstanceWithRules(base::StrCat({kCanonicalPath, "$script"}));
  LoadContentHashList();
  NavigateToURL(PageURL());

  EXPECT_EQ("error", LoadScript("b.com", kListedScriptPath));
  EXPECT_EQ(1ULL, AdsBlocked());
  ExpectContentHashResult(ContentHashResult::kBlocked);
}

IN_PROC_BROWSER_TEST_F(ContentHashBlockingTest, UnlistedScriptRuns) {
  UpdateAdBlockInstanceWithRules(base::StrCat({kCanonicalPath, "$script"}));
  LoadContentHashList();
  NavigateToURL(PageURL());

  EXPECT_EQ("unlisted", LoadScript("b.com", kUnlistedScriptPath));
  EXPECT_EQ(0ULL, AdsBlocked());
  // Held and checked, not skipped.
  ExpectContentHashResult(ContentHashResult::kAllowed);
}

IN_PROC_BROWSER_TEST_F(ContentHashBlockingTest, ShieldsDownRuns) {
  UpdateAdBlockInstanceWithRules(base::StrCat({kCanonicalPath, "$script"}));
  LoadContentHashList();
  ShieldsDown(PageURL());
  NavigateToURL(PageURL());

  EXPECT_EQ("original", LoadScript("b.com", kListedScriptPath));
  EXPECT_EQ(0ULL, AdsBlocked());
  ExpectContentHashResult(std::nullopt);
}

IN_PROC_BROWSER_TEST_F(ContentHashBlockingTest, ExceptionRuleRuns) {
  UpdateAdBlockInstanceWithRules(
      base::StrCat({kCanonicalPath, "$script\n@@", kCanonicalPath, "$script"}));
  LoadContentHashList();
  NavigateToURL(PageURL());

  EXPECT_EQ("original", LoadScript("b.com", kListedScriptPath));
  EXPECT_EQ(0ULL, AdsBlocked());
  ExpectContentHashResult(ContentHashResult::kAllowed);
}

IN_PROC_BROWSER_TEST_F(ContentHashBlockingTest, OriginalUrlExceptionRuns) {
  UpdateAdBlockInstanceWithRules(
      base::StrCat({kCanonicalPath, "$script\n@@||b.com^$script"}));
  LoadContentHashList();
  NavigateToURL(PageURL());

  EXPECT_EQ("original", LoadScript("b.com", kListedScriptPath));
  EXPECT_EQ(0ULL, AdsBlocked());
  ExpectContentHashResult(ContentHashResult::kAllowed);
}

IN_PROC_BROWSER_TEST_F(ContentHashBlockingTest,
                       OriginalUrlExceptionDoesNotOverrideImportant) {
  UpdateAdBlockInstanceWithRules(
      base::StrCat({kCanonicalPath, "$script,important\n@@||b.com^$script"}));
  LoadContentHashList();
  NavigateToURL(PageURL());

  EXPECT_EQ("error", LoadScript("b.com", kListedScriptPath));
  EXPECT_EQ(1ULL, AdsBlocked());
  ExpectContentHashResult(ContentHashResult::kBlocked);
}

// A host+path entry checks the copy as if it were on the tracker's usual host,
// so host-anchored $redirect rules apply to it.
IN_PROC_BROWSER_TEST_F(ContentHashBlockingTest,
                       HostPathReplacedByHostAnchoredRedirectRule) {
  UpdateAdBlockResources(
      base::StrCat({R"([{"name": "carb-stub.js", "aliases": [],
            "kind": {"mime": "application/javascript"}, "content": ")",
                    base::Base64Encode(kStubScript), R"("}])"}));
  UpdateAdBlockInstanceWithRules(kHostAnchoredRedirectRule);
  LoadContentHashList({{kListedScript, kCanonicalHostPath}});
  NavigateToURL(PageURL());

  // The canonical URL also drops the test server's port, or the rule wouldn't
  // match.
  EXPECT_EQ("stub", LoadScript("b.com", kListedScriptPath));
  EXPECT_EQ(1ULL, AdsBlocked());
  ExpectContentHashResult(ContentHashResult::kReplaced);
}

// A path-only entry keeps the copy's host, so the host-anchored $redirect
// doesn't match; list membership still blocks the copy.
IN_PROC_BROWSER_TEST_F(ContentHashBlockingTest,
                       PathOnlyBlockedDespiteHostAnchoredRedirectRule) {
  UpdateAdBlockResources(
      base::StrCat({R"([{"name": "carb-stub.js", "aliases": [],
            "kind": {"mime": "application/javascript"}, "content": ")",
                    base::Base64Encode(kStubScript), R"("}])"}));
  UpdateAdBlockInstanceWithRules(kHostAnchoredRedirectRule);
  LoadContentHashList();
  NavigateToURL(PageURL());

  EXPECT_EQ("error", LoadScript("b.com", kListedScriptPath));
  EXPECT_EQ(1ULL, AdsBlocked());
  ExpectContentHashResult(ContentHashResult::kBlocked);
}

// Standard mode's first-party unblocking doesn't apply to CARB.
IN_PROC_BROWSER_TEST_F(ContentHashBlockingTest, FirstPartyBlocked) {
  UpdateAdBlockInstanceWithRules(base::StrCat({kCanonicalPath, "$script"}));
  LoadContentHashList();
  NavigateToURL(PageURL());

  EXPECT_EQ("error", LoadScript("a.com", kListedScriptPath));
  EXPECT_EQ(1ULL, AdsBlocked());
  ExpectContentHashResult(ContentHashResult::kBlocked);
}

IN_PROC_BROWSER_TEST_F(ContentHashBlockingTest,
                       FirstPartyReplacedByRedirectRule) {
  UpdateAdBlockResources(
      base::StrCat({R"([{"name": "carb-stub.js", "aliases": [],
            "kind": {"mime": "application/javascript"}, "content": ")",
                    base::Base64Encode(kStubScript), R"("}])"}));
  UpdateAdBlockInstanceWithRules(
      base::StrCat({kCanonicalPath, "$script,redirect=carb-stub.js"}));
  LoadContentHashList();
  NavigateToURL(PageURL());

  EXPECT_EQ("stub", LoadScript("a.com", kListedScriptPath));
  EXPECT_EQ(1ULL, AdsBlocked());
  ExpectContentHashResult(ContentHashResult::kReplaced);
}

class ContentHashBlockingDisabledTest : public ContentHashBlockingTestBase {
 public:
  ContentHashBlockingDisabledTest() {
    feature_list_.InitAndDisableFeature(
        brave_shields::features::kBraveAdblockContentHashBlocking);
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

IN_PROC_BROWSER_TEST_F(ContentHashBlockingDisabledTest, ListedScriptRuns) {
  UpdateAdBlockInstanceWithRules(base::StrCat({kCanonicalPath, "$script"}));
  LoadContentHashList();
  NavigateToURL(PageURL());

  EXPECT_EQ("original", LoadScript("b.com", kListedScriptPath));
  EXPECT_EQ(0ULL, AdsBlocked());
  ExpectContentHashResult(std::nullopt);
}
