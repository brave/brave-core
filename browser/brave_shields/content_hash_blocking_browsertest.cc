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
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/functional/bind.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/test_future.h"
#include "base/threading/thread_restrictions.h"
#include "brave/browser/brave_browser_process.h"
#include "brave/browser/brave_shields/ad_block_service_browsertest.h"
#include "brave/components/brave_shields/content/browser/content_hash_checker.h"
#include "brave/components/brave_shields/core/browser/ad_block_service.h"
#include "brave/components/brave_shields/core/browser/content_hash_list.h"
#include "brave/components/brave_shields/core/common/features.h"
#include "brave/components/brave_shields/core/common/pref_names.h"
#include "chrome/browser/content_settings/cookie_settings_factory.h"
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
#include "url/origin.h"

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
constexpr char kFirstPartyRedirectRule[] =
    "/tracker/fp.js$script,1p,redirect=carb-stub.js";

// Same size, so the unlisted body is hashed rather than skipped on size.
constexpr char kListedScript[] = "window.carbResult = 'original';";
constexpr char kUnlistedScript[] = "window.carbResult = 'unlisted';";
constexpr char kStubScript[] = "window.carbResult = 'stub';";
constexpr char kHostStubScript[] = "window.carbResult = 'host stub';";

// Worker main scripts. Each body's side effect names itself; listed and
// unlisted bodies have the same size, so unlisted ones are hashed too.
constexpr char kListedServiceWorkerPath[] = "/sw_listed.js";
constexpr char kUnlistedServiceWorkerPath[] = "/sw_unlisted.js";
// Like server-side GTM's first-party service worker.
constexpr char kSgtmServiceWorkerPath[] = "/_/service_worker/6150/sw.js";
constexpr char kSgtmCanonicalPath[] = "/service_worker/6al0/sw.js";
constexpr char kListedServiceWorker[] =
    "self.oninstall = e => e.waitUntil(caches.open('listed'));";
constexpr char kUnlistedServiceWorker[] =
    "self.oninstall = e => e.waitUntil(caches.open('unlist'));";
constexpr char kStubServiceWorker[] =
    "self.oninstall = e => e.waitUntil(caches.open('stub'));";
constexpr char kListedWorkerPath[] = "/worker_listed.js";
constexpr char kListedWorker[] = "postMessage('original');";

constexpr char kResultHistogram[] = "Brave.Shields.ContentHash.Result";
constexpr char kWorkerResultHistogram[] =
    "Brave.Shields.ContentHash.Worker.Result";

// Mirrors ContentHashResult in content_hash_body_handler.cc.
enum class ContentHashResult {
  kAllowed = 1,
  kBlocked = 2,
  kReplaced = 3,
  kSizeMismatch = 4,
  kPrefixMismatch = 5,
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

// Resolves to the names of the caches the worker's install created, "none" if
// it created none, or "error" if registration failed.
constexpr char kRegisterServiceWorker[] = R"(
  (async () => {
    let reg;
    try {
      reg = await navigator.serviceWorker.register($1);
    } catch (e) {
      return 'error';
    }
    const worker = reg.installing || reg.waiting || reg.active;
    await new Promise(resolve => {
      const check = () => {
        if (worker.state === 'activated' || worker.state === 'redundant') {
          resolve();
        }
      };
      worker.addEventListener('statechange', check);
      check();
    });
    return (await caches.keys()).sort().join(',') || 'none';
  })())";

// Clears caches, updates the registration for $1 and resolves like
// kRegisterServiceWorker, or "unchanged" if the update found the same script.
constexpr char kUpdateServiceWorker[] = R"(
  (async () => {
    for (const key of await caches.keys()) {
      await caches.delete(key);
    }
    const reg = await navigator.serviceWorker.getRegistration($1);
    await reg.update();
    const worker = reg.installing || reg.waiting;
    if (!worker) {
      return 'unchanged';
    }
    await new Promise(resolve => {
      const check = () => {
        if (worker.state === 'activated' || worker.state === 'redundant') {
          resolve();
        }
      };
      worker.addEventListener('statechange', check);
      check();
    });
    return (await caches.keys()).sort().join(',') || 'none';
  })())";

// Resolves to the worker's first message, or "error" if it failed to load.
constexpr char kStartWorker[] = R"(
  new Promise(resolve => {
    const worker = new Worker($1);
    worker.onmessage = e => resolve(e.data);
    worker.onerror = () => resolve('error');
  }))";

std::string LargeScript(char fill, size_t length = 200000) {
  return base::StrCat({"/*", std::string(length, fill), "*/", kUnlistedScript});
}

std::unique_ptr<net::test_server::HttpResponse> HandleScriptRequest(
    const net::test_server::HttpRequest& request) {
  const GURL url = request.GetURL();
  const std::string_view path = url.path();
  std::string_view body;
  std::string large_body;
  if (path == kListedScriptPath) {
    body = kListedScript;
  } else if (path == "/prefix.js" || path == "/prefix-hit.js") {
    large_body = LargeScript(path == "/prefix.js" ? 'x' : 'a');
    body = large_body;
  } else if (path == "/large-relay.js") {
    large_body = LargeScript('x', 1200000);
    body = large_body;
  } else if (path == kUnlistedScriptPath) {
    body = kUnlistedScript;
  } else if (path == kListedServiceWorkerPath ||
             path == kSgtmServiceWorkerPath) {
    body = kListedServiceWorker;
  } else if (path == kUnlistedServiceWorkerPath) {
    body = kUnlistedServiceWorker;
  } else if (path == kListedWorkerPath) {
    body = kListedWorker;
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
    https_server_.RegisterRequestHandler(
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

  void LoadWorkerContentHashList() {
    LoadContentHashList({{kListedServiceWorker, kCanonicalPath},
                         {kListedWorker, kCanonicalPath}});
  }

  void SetUpHostPathScript(const std::string& rules) {
    UpdateAdBlockResources(base::StrCat({
        R"([{"name":"carb-stub.js","kind":{"mime":"application/javascript"},
             "content":")",
        base::Base64Encode(kStubScript),
        R"("},{"name":"carb-host.js","kind":{"mime":"application/javascript"},
             "content":")",
        base::Base64Encode(kHostStubScript),
        R"("},{"name":"carb-invalid.js","kind":{"mime":"application/javascript"},
             "content":"!!!"}])"}));
    UpdateAdBlockInstanceWithRules(rules);
    LoadContentHashList({{kListedScript, kCanonicalHostPath}});
    NavigateToURL(PageURL());
  }

  GURL HttpsPageURL() { return https_server_.GetURL("a.com", "/simple.html"); }

  content::EvalJsResult RegisterServiceWorker(std::string_view path) {
    return content::EvalJs(web_contents(),
                           content::JsReplace(kRegisterServiceWorker, path));
  }

  content::EvalJsResult UpdateServiceWorker(std::string_view path) {
    return content::EvalJs(web_contents(),
                           content::JsReplace(kUpdateServiceWorker, path));
  }

  content::EvalJsResult StartWorker(std::string_view path) {
    return content::EvalJs(web_contents(),
                           content::JsReplace(kStartWorker, path));
  }

  // Worker results are recorded in the browser process.
  void ExpectWorkerResult(std::optional<ContentHashResult> result) {
    if (!result) {
      histogram_tester_.ExpectTotalCount(kWorkerResultHistogram, 0);
      return;
    }
    histogram_tester_.ExpectUniqueSample(kWorkerResultHistogram, *result, 1);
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

class ContentHashPrefixTestBase : public ContentHashBlockingTestBase {
 protected:
  void LoadVerifiedFixture() {
    const auto body = LargeScript('a');
    const auto digest = crypto::hash::Sha256(body);
    const auto hash = base::HexEncodeLower(digest);
    auto* list = brave_shields::ContentHashList::GetInstance();
    base::ScopedAllowBlockingForTesting allow_blocking;
    base::ScopedTempDir dir;
    ASSERT_TRUE(dir.CreateUniqueTempDir());
    const auto path = dir.GetPath().AppendASCII("list");
    ASSERT_TRUE(base::WriteFile(dir.GetPath().AppendASCII(hash), body));
    ASSERT_TRUE(base::WriteFile(
        path, base::StrCat({hash, ",", base::NumberToString(body.size()), ",",
                            kCanonicalPath, "\n"})));
    list->LoadFromFile(path, dir.GetPath());
    ASSERT_TRUE(
        base::test::RunUntil([&]() { return list->Find(digest) != nullptr; }));
  }

  void CheckLargeMiss(ContentHashResult outcome,
                      std::string_view path = "/prefix.js",
                      size_t length = 200000) {
    NavigateToURL(PageURL());
    // SRI checks the buffered prefix and every byte streamed through
    // afterwards.
    const auto integrity = base::StrCat(
        {"sha256-",
         base::Base64Encode(crypto::hash::Sha256(LargeScript('x', length)))});
    EXPECT_EQ("unlisted", content::EvalJs(web_contents(),
                                          content::JsReplace(R"(
    new Promise(resolve => {
      const script = document.createElement('script');
      script.src = $2;
      script.integrity = $1;
      script.onload = () => resolve(window.carbResult);
      script.onerror = () => resolve('error');
      document.head.appendChild(script);
    }))",
                                                             integrity, path)));
    ExpectContentHashResult(outcome);
  }
};

class ContentHashFrameOnlyTest : public ContentHashPrefixTestBase {
 private:
  base::test::ScopedFeatureList feature_list_{
      brave_shields::features::kBraveAdblockContentHashBlocking};
};

IN_PROC_BROWSER_TEST_F(ContentHashFrameOnlyTest, PrefixMissPreservesAllBytes) {
  ASSERT_NO_FATAL_FAILURE(LoadVerifiedFixture());
  CheckLargeMiss(ContentHashResult::kPrefixMismatch);
}

IN_PROC_BROWSER_TEST_F(ContentHashFrameOnlyTest, PrefixHitStillBlocks) {
  UpdateAdBlockInstanceWithRules(base::StrCat({kCanonicalPath, "$script"}));
  ASSERT_NO_FATAL_FAILURE(LoadVerifiedFixture());
  NavigateToURL(PageURL());
  EXPECT_EQ("error", LoadScript("b.com", "/prefix-hit.js"));
  ExpectContentHashResult(ContentHashResult::kBlocked);
}

IN_PROC_BROWSER_TEST_F(ContentHashFrameOnlyTest, WorkersSkippedByDefault) {
  UpdateAdBlockInstanceWithRules(base::StrCat({kCanonicalPath, "$script"}));
  LoadContentHashList({{kListedScript, kCanonicalPath},
                       {kListedServiceWorker, kCanonicalPath},
                       {kListedWorker, kCanonicalPath}});
  NavigateToURL(HttpsPageURL());

  const auto load_script = content::JsReplace(kLoadScript, kListedScriptPath);
  EXPECT_EQ("error", content::EvalJs(web_contents(), load_script));
  ExpectContentHashResult(ContentHashResult::kBlocked);
  EXPECT_EQ("original", StartWorker(kListedWorkerPath));
  ASSERT_EQ("listed", RegisterServiceWorker(kListedServiceWorkerPath));
  EXPECT_EQ("unchanged", UpdateServiceWorker(kListedServiceWorkerPath));
  ExpectWorkerResult(std::nullopt);
}

class ContentHashDeliveryTest : public ContentHashPrefixTestBase {
 public:
  ContentHashDeliveryTest() {
    feature_list_.InitAndEnableFeatureWithParameters(
        brave_shields::features::kBraveAdblockContentHashBlocking,
        {{"measure_delivery", "true"},
         {"prefill", "true"},
         {"network_queue", "true"}});
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

IN_PROC_BROWSER_TEST_F(ContentHashDeliveryTest, StreamedMissPreservesAllBytes) {
  ASSERT_NO_FATAL_FAILURE(LoadVerifiedFixture());
  CheckLargeMiss(ContentHashResult::kPrefixMismatch);
}

IN_PROC_BROWSER_TEST_F(ContentHashDeliveryTest, FullBufferPreservesAllBytes) {
  // Hold a same-size miss to EOF. The approved body exceeds pipe capacity.
  LoadContentHashList({{LargeScript('a'), kCanonicalPath}});
  CheckLargeMiss(ContentHashResult::kAllowed);
}

IN_PROC_BROWSER_TEST_F(ContentHashDeliveryTest, BlockSendsNoOriginal) {
  UpdateAdBlockInstanceWithRules(base::StrCat({kCanonicalPath, "$script"}));
  ASSERT_NO_FATAL_FAILURE(LoadVerifiedFixture());
  NavigateToURL(PageURL());
  EXPECT_EQ("error", LoadScript("b.com", "/prefix-hit.js"));
  EXPECT_EQ("undefined",
            content::EvalJs(web_contents(), "typeof window.carbResult"));
  ExpectContentHashResult(ContentHashResult::kBlocked);
}

IN_PROC_BROWSER_TEST_F(ContentHashDeliveryTest, ReplacementSendsOnlyStub) {
  UpdateAdBlockResources(base::StrCat(
      {R"([{"name":"carb-stub.js","aliases":[],"kind":{"mime":"application/javascript"},"content":")",
       base::Base64Encode(kStubScript), R"("}])"}));
  UpdateAdBlockInstanceWithRules(
      base::StrCat({kCanonicalPath, "$script,redirect=carb-stub.js"}));
  ASSERT_NO_FATAL_FAILURE(LoadVerifiedFixture());
  NavigateToURL(PageURL());
  EXPECT_EQ("stub", LoadScript("b.com", "/prefix-hit.js"));
  ExpectContentHashResult(ContentHashResult::kReplaced);
}

class ContentHashWidePipeTest : public ContentHashPrefixTestBase {
 public:
  ContentHashWidePipeTest() {
    feature_list_.InitAndEnableFeatureWithParameters(
        brave_shields::features::kBraveAdblockContentHashBlocking,
        {{"measure_delivery", "true"},
         {"prefill", "true"},
         {"pipe_kib", "1024"}});
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

IN_PROC_BROWSER_TEST_F(ContentHashWidePipeTest, PreservesLargerThanPipe) {
  ASSERT_NO_FATAL_FAILURE(LoadVerifiedFixture());
  CheckLargeMiss(ContentHashResult::kPrefixMismatch, "/large-relay.js",
                 1200000);
}

IN_PROC_BROWSER_TEST_F(ContentHashWidePipeTest, BlockStillSuppressesOriginal) {
  UpdateAdBlockInstanceWithRules(base::StrCat({kCanonicalPath, "$script"}));
  ASSERT_NO_FATAL_FAILURE(LoadVerifiedFixture());
  NavigateToURL(PageURL());
  EXPECT_EQ("error", LoadScript("b.com", "/prefix-hit.js"));
  EXPECT_EQ("undefined",
            content::EvalJs(web_contents(), "typeof window.carbResult"));
  ExpectContentHashResult(ContentHashResult::kBlocked);
}

class ContentHashSelectivePipeTest : public ContentHashPrefixTestBase {
 public:
  ContentHashSelectivePipeTest() {
    feature_list_.InitAndEnableFeatureWithParameters(
        brave_shields::features::kBraveAdblockContentHashBlocking,
        {{"measure_delivery", "true"},
         {"prefill", "true"},
         {"selective", "true"}});
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

IN_PROC_BROWSER_TEST_F(ContentHashSelectivePipeTest, PreservesStreamedMiss) {
  ASSERT_NO_FATAL_FAILURE(LoadVerifiedFixture());
  CheckLargeMiss(ContentHashResult::kPrefixMismatch, "/large-relay.js",
                 1200000);
}

IN_PROC_BROWSER_TEST_F(ContentHashSelectivePipeTest, StillChecksLargeHit) {
  UpdateAdBlockInstanceWithRules(base::StrCat({kCanonicalPath, "$script"}));
  ASSERT_NO_FATAL_FAILURE(LoadVerifiedFixture());
  NavigateToURL(PageURL());
  EXPECT_EQ("error", LoadScript("b.com", "/prefix-hit.js"));
  EXPECT_EQ("undefined",
            content::EvalJs(web_contents(), "typeof window.carbResult"));
  ExpectContentHashResult(ContentHashResult::kBlocked);
}

// Exercise the original POC behavior with worker handling explicitly enabled.
class ContentHashBlockingTest : public ContentHashBlockingTestBase {
 private:
  base::test::ScopedFeatureList feature_list_{
      {brave_shields::features::kBraveAdblockContentHashBlocking,
       brave_shields::features::kBraveAdblockContentHashWorkers}};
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

// On a.com the fetched copy is first-party, but cdn.tracker.com isn't.
IN_PROC_BROWSER_TEST_F(ContentHashBlockingTest,
                       HostPathRecoversFirstPartyStub) {
  SetUpHostPathScript(kFirstPartyRedirectRule);

  EXPECT_EQ("stub", LoadScript("a.com", kListedScriptPath));
  EXPECT_EQ(1ULL, AdsBlocked());
  ExpectContentHashResult(ContentHashResult::kReplaced);
}

IN_PROC_BROWSER_TEST_F(ContentHashBlockingTest, HostRedirectTakesPriority) {
  SetUpHostPathScript(base::StrCat(
      {kFirstPartyRedirectRule,
       "\n||tracker.com/tracker/fp.js$script,redirect=carb-host.js"}));

  EXPECT_EQ("host stub", LoadScript("a.com", kListedScriptPath));
  ExpectContentHashResult(ContentHashResult::kReplaced);
}

IN_PROC_BROWSER_TEST_F(ContentHashBlockingTest, MissingHostResourceFallsBack) {
  SetUpHostPathScript(
      "||tracker.com/tracker/fp.js$script,redirect=missing.js\n"
      "/tracker/fp.js$script,1p,redirect-rule=carb-stub.js");

  EXPECT_EQ("stub", LoadScript("a.com", kListedScriptPath));
  ExpectContentHashResult(ContentHashResult::kReplaced);
}

IN_PROC_BROWSER_TEST_F(ContentHashBlockingTest, InvalidFallbackResourceBlocks) {
  // The resource store drops the invalid base64, leaving no usable redirect.
  SetUpHostPathScript("/tracker/fp.js$script,1p,redirect=carb-invalid.js");

  EXPECT_EQ("error", LoadScript("a.com", kListedScriptPath));
  EXPECT_EQ(1ULL, AdsBlocked());
  ExpectContentHashResult(ContentHashResult::kBlocked);
}

IN_PROC_BROWSER_TEST_F(ContentHashBlockingTest, HostExceptionPreventsFallback) {
  SetUpHostPathScript(base::StrCat(
      {kFirstPartyRedirectRule, "\n@@||tracker.com/tracker/fp.js$script"}));

  EXPECT_EQ("original", LoadScript("a.com", kListedScriptPath));
  EXPECT_EQ(0ULL, AdsBlocked());
  ExpectContentHashResult(ContentHashResult::kAllowed);
}

IN_PROC_BROWSER_TEST_F(ContentHashBlockingTest,
                       OriginalExceptionPreventsFallback) {
  SetUpHostPathScript(base::StrCat(
      {kFirstPartyRedirectRule, "\n@@", kListedScriptPath, "$script"}));

  EXPECT_EQ("original", LoadScript("a.com", kListedScriptPath));
  EXPECT_EQ(0ULL, AdsBlocked());
  ExpectContentHashResult(ContentHashResult::kAllowed);
}

IN_PROC_BROWSER_TEST_F(ContentHashBlockingTest, ImportantHostPreventsFallback) {
  SetUpHostPathScript(
      base::StrCat({kFirstPartyRedirectRule,
                    "\n||tracker.com/tracker/fp.js$script,important", "\n@@",
                    kListedScriptPath, "$script"}));

  EXPECT_EQ("error", LoadScript("a.com", kListedScriptPath));
  ExpectContentHashResult(ContentHashResult::kBlocked);
}

IN_PROC_BROWSER_TEST_F(ContentHashBlockingTest, FallbackExceptionKeepsBlock) {
  SetUpHostPathScript(
      base::StrCat({kFirstPartyRedirectRule, "\n@@/tracker/fp.js$script,1p"}));

  EXPECT_EQ("error", LoadScript("a.com", kListedScriptPath));
  ExpectContentHashResult(ContentHashResult::kBlocked);
}

IN_PROC_BROWSER_TEST_F(ContentHashBlockingTest, ImportantFallbackKeepsBlock) {
  SetUpHostPathScript(base::StrCat(
      {kFirstPartyRedirectRule, "\n/tracker/fp.js$script,1p,important"}));

  EXPECT_EQ("error", LoadScript("a.com", kListedScriptPath));
  ExpectContentHashResult(ContentHashResult::kBlocked);
}

IN_PROC_BROWSER_TEST_F(ContentHashBlockingTest, ReportsFallbackUrl) {
  SetUpHostPathScript(kFirstPartyRedirectRule);
  using brave_shields::ContentHashChecker;
  ContentHashChecker checker(g_brave_browser_process->ad_block_service(),
                             brave_shields::ContentHashList::GetInstance(),
                             content_settings(),
                             CookieSettingsFactory::GetForProfile(profile()));
  ContentHashChecker::Request request;
  request.url = PageURL().Resolve("/GT7h68ox.js?v=2#fragment");
  request.sha256 = crypto::hash::Sha256(kListedScript);
  request.size = std::string_view(kListedScript).size();
  request.top_frame_url = PageURL();
  request.initiator = url::Origin::Create(PageURL());
  request.want_devtools_info = true;
  base::test::TestFuture<ContentHashChecker::Result> future;
  checker.Check(request, future.GetCallback());

  const auto& result = future.Get();
  EXPECT_EQ(kStubScript, result.replacement);
  EXPECT_EQ(PageURL().Resolve("/tracker/fp.js?v=2"), result.canonical_url);
  ASSERT_TRUE(result.devtools_info);
  const auto& info = *result.devtools_info;
  EXPECT_EQ(request.url, info.request_url);
  EXPECT_EQ(result.canonical_url, info.checked_url);
  EXPECT_TRUE(info.blocked);
  EXPECT_TRUE(info.has_mock_data);
  EXPECT_FALSE(info.did_match_exception);
  EXPECT_FALSE(info.did_match_important_rule);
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

// A listed service worker is replaced with a no-op rather than blocked, so the
// registration succeeds but the original never runs.
IN_PROC_BROWSER_TEST_F(ContentHashBlockingTest, ServiceWorkerReplacedWithNoOp) {
  UpdateAdBlockInstanceWithRules(base::StrCat({kCanonicalPath, "$script"}));
  LoadWorkerContentHashList();
  NavigateToURL(HttpsPageURL());

  EXPECT_EQ("none", RegisterServiceWorker(kListedServiceWorkerPath));
  // No frame to attribute it to.
  EXPECT_EQ(0ULL, AdsBlocked());
  ExpectWorkerResult(ContentHashResult::kReplaced);
}

IN_PROC_BROWSER_TEST_F(ContentHashBlockingTest, ServiceWorkerKeepsNoOp) {
  UpdateAdBlockResources(
      base::StrCat({R"([{"name": "carb-sw-stub.js", "aliases": [],
            "kind": {"mime": "application/javascript"}, "content": ")",
                    base::Base64Encode(kStubServiceWorker), R"("}])"}));
  UpdateAdBlockInstanceWithRules(
      "/tracker/fp.js$script,1p,redirect=carb-sw-stub.js");
  LoadContentHashList({{kListedServiceWorker, kCanonicalHostPath}});
  NavigateToURL(HttpsPageURL());

  EXPECT_EQ("none", RegisterServiceWorker(kListedServiceWorkerPath));
  ExpectWorkerResult(ContentHashResult::kReplaced);
}

IN_PROC_BROWSER_TEST_F(ContentHashBlockingTest,
                       ServiceWorkerReplacedByRedirectRule) {
  UpdateAdBlockResources(
      base::StrCat({R"([{"name": "carb-sw-stub.js", "aliases": [],
            "kind": {"mime": "application/javascript"}, "content": ")",
                    base::Base64Encode(kStubServiceWorker), R"("}])"}));
  UpdateAdBlockInstanceWithRules(
      base::StrCat({kCanonicalPath, "$script,redirect=carb-sw-stub.js"}));
  LoadWorkerContentHashList();
  NavigateToURL(HttpsPageURL());

  EXPECT_EQ("stub", RegisterServiceWorker(kListedServiceWorkerPath));
  ExpectWorkerResult(ContentHashResult::kReplaced);
}

IN_PROC_BROWSER_TEST_F(ContentHashBlockingTest, UnlistedServiceWorkerRuns) {
  UpdateAdBlockInstanceWithRules(base::StrCat({kCanonicalPath, "$script"}));
  LoadWorkerContentHashList();
  NavigateToURL(HttpsPageURL());

  EXPECT_EQ("unlist", RegisterServiceWorker(kUnlistedServiceWorkerPath));
  // Held and checked, not skipped.
  ExpectWorkerResult(ContentHashResult::kAllowed);
}

// Server-side GTM serves its service worker from the site's own host.
IN_PROC_BROWSER_TEST_F(ContentHashBlockingTest, SgtmServiceWorkerReplaced) {
  UpdateAdBlockInstanceWithRules(base::StrCat({kSgtmCanonicalPath, "$script"}));
  LoadContentHashList({{kListedServiceWorker, kSgtmCanonicalPath}});
  NavigateToURL(HttpsPageURL());

  EXPECT_EQ("none", RegisterServiceWorker(kSgtmServiceWorkerPath));
  ExpectWorkerResult(ContentHashResult::kReplaced);
}

// An installed tracker worker is neutralized on its next update.
IN_PROC_BROWSER_TEST_F(ContentHashBlockingTest,
                       InstalledServiceWorkerReplacedOnUpdate) {
  UpdateAdBlockInstanceWithRules(base::StrCat({kCanonicalPath, "$script"}));
  NavigateToURL(HttpsPageURL());
  // No list yet, so the original installs.
  ASSERT_EQ("listed", RegisterServiceWorker(kListedServiceWorkerPath));
  ExpectWorkerResult(std::nullopt);

  LoadWorkerContentHashList();
  // The server still sends the original; a new version means the browser
  // stored different bytes, and no cache means the original didn't run.
  EXPECT_EQ("none", UpdateServiceWorker(kListedServiceWorkerPath));
  ExpectWorkerResult(ContentHashResult::kReplaced);
}

IN_PROC_BROWSER_TEST_F(ContentHashBlockingTest, ScriptSizeMismatchThenReload) {
  UpdateAdBlockInstanceWithRules(base::StrCat({kCanonicalPath, "$script"}));
  LoadWorkerContentHashList();  // Script size falls between the two sizes.
  NavigateToURL(PageURL());

  EXPECT_EQ("unlisted", LoadScript("b.com", kUnlistedScriptPath));
  ExpectContentHashResult(ContentHashResult::kSizeMismatch);
  histogram_tester_.ExpectTotalCount("Brave.Shields.ContentHash.HashTime", 0);
  histogram_tester_.ExpectTotalCount("Brave.Shields.ContentHash.CheckTime", 0);

  // Same renderer and maximum; the newly eligible size must reach the checker.
  LoadContentHashList({{kListedServiceWorker, kCanonicalPath},
                       {kListedScript, kCanonicalPath}});
  EXPECT_EQ("error", LoadScript("b.com", kListedScriptPath));
  content::FetchHistogramsFromChildProcesses();
  metrics::SubprocessMetricsProvider::MergeHistogramDeltasForTesting();
  histogram_tester_.ExpectBucketCount(kResultHistogram,
                                      ContentHashResult::kBlocked, 1);
  histogram_tester_.ExpectTotalCount("Brave.Shields.ContentHash.HashTime", 1);
  histogram_tester_.ExpectTotalCount("Brave.Shields.ContentHash.CheckTime", 1);
}

IN_PROC_BROWSER_TEST_F(ContentHashBlockingTest, WorkerSizeMismatch) {
  UpdateAdBlockInstanceWithRules(base::StrCat({kCanonicalPath, "$script"}));
  LoadContentHashList({{kListedServiceWorker, kCanonicalPath}});
  NavigateToURL(HttpsPageURL());

  EXPECT_EQ("original", StartWorker(kListedWorkerPath));
  ExpectWorkerResult(ContentHashResult::kSizeMismatch);
  histogram_tester_.ExpectTotalCount(
      "Brave.Shields.ContentHash.Worker.HashTime", 0);
  histogram_tester_.ExpectTotalCount(
      "Brave.Shields.ContentHash.Worker.CheckTime", 0);
}

IN_PROC_BROWSER_TEST_F(ContentHashBlockingTest, DedicatedWorkerBlocked) {
  UpdateAdBlockInstanceWithRules(base::StrCat({kCanonicalPath, "$script"}));
  LoadWorkerContentHashList();
  NavigateToURL(HttpsPageURL());

  EXPECT_EQ("error", StartWorker(kListedWorkerPath));
  ExpectWorkerResult(ContentHashResult::kBlocked);
}

class ContentHashForceBlockTest : public ContentHashBlockingTestBase {
 public:
  ContentHashForceBlockTest() {
    feature_list_.InitAndEnableFeatureWithParameters(
        brave_shields::features::kBraveAdblockContentHashBlocking,
        {{"force_block", "true"}});
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

IN_PROC_BROWSER_TEST_F(ContentHashForceBlockTest, SkipsFallback) {
  SetUpHostPathScript(kFirstPartyRedirectRule);

  EXPECT_EQ("error", LoadScript("a.com", kListedScriptPath));
  ExpectContentHashResult(ContentHashResult::kBlocked);
}

class ContentHashBlockingDisabledTest : public ContentHashBlockingTestBase {
 public:
  ContentHashBlockingDisabledTest() {
    feature_list_.InitWithFeatures(
        {brave_shields::features::kBraveAdblockContentHashWorkers},
        {brave_shields::features::kBraveAdblockContentHashBlocking});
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

IN_PROC_BROWSER_TEST_F(ContentHashBlockingDisabledTest, WorkersRequireParent) {
  UpdateAdBlockInstanceWithRules(base::StrCat({kCanonicalPath, "$script"}));
  LoadWorkerContentHashList();
  NavigateToURL(HttpsPageURL());

  EXPECT_EQ("original", StartWorker(kListedWorkerPath));
  EXPECT_EQ("listed", RegisterServiceWorker(kListedServiceWorkerPath));
  ExpectWorkerResult(std::nullopt);
}
