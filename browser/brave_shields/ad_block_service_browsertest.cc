/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "brave/browser/brave_shields/ad_block_service_browsertest.h"

#include <algorithm>
#include <atomic>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/base64.h"
#include "base/check.h"
#include "base/containers/flat_set.h"
#include "base/containers/span.h"
#include "base/files/file_util.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/metrics/histogram_samples.h"
#include "base/path_service.h"
#include "base/pickle.h"
#include "base/task/sequenced_task_runner.h"
#include "base/test/bind.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/test_future.h"
#include "base/test/thread_test_helper.h"
#include "base/threading/thread_restrictions.h"
#include "brave/app/brave_command_ids.h"
#include "brave/browser/brave_browser_process.h"
#include "brave/browser/brave_content_browser_client.h"
#include "brave/browser/brave_shields/ad_block_browser_test_helper.h"
#include "brave/browser/net/brave_ad_block_tp_network_delegate_helper.h"
#include "brave/components/ai_chat/core/common/buildflags/buildflags.h"
#include "brave/components/brave_shields/content/browser/shields_settings_origin.h"
#include "brave/components/brave_shields/core/browser/ad_block_component_service_manager.h"
#include "brave/components/brave_shields/core/browser/ad_block_custom_filters_provider.h"
#include "brave/components/brave_shields/core/browser/ad_block_default_resource_provider.h"
#include "brave/components/brave_shields/core/browser/ad_block_engine.h"
#include "brave/components/brave_shields/core/browser/ad_block_engine_wrapper.h"
#include "brave/components/brave_shields/core/browser/ad_block_service.h"
#include "brave/components/brave_shields/core/browser/ad_block_subscription_service_manager.h"
#include "brave/components/brave_shields/core/browser/ad_block_subscription_service_manager_observer.h"
#include "brave/components/brave_shields/core/browser/brave_shields_utils.h"
#include "brave/components/brave_shields/core/browser/filter_list_catalog_entry.h"
#include "brave/components/brave_shields/core/common/brave_shield_constants.h"
#include "brave/components/brave_shields/core/common/features.h"
#include "brave/components/brave_shields/core/common/pref_names.h"
#include "brave/components/brave_shields/core/test/ad_block_service_test_observer.h"
#include "brave/components/brave_shields/core/test/test_filters_provider.h"
#include "brave/components/constants/brave_paths.h"
#include "brave/components/de_amp/common/pref_names.h"
#include "brave/components/playlist/core/common/buildflags/buildflags.h"
#include "brave/components/speedreader/common/buildflags/buildflags.h"
#include "build/build_config.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/common/chrome_isolated_world_ids.h"
#include "chrome/test/base/chrome_test_utils.h"
#include "chrome/test/base/platform_browser_test.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/prefs/pref_service.h"
#include "content/common/features.h"
#include "content/public/browser/service_worker_context.h"
#include "content/public/browser/service_worker_running_info.h"
#include "content/public/browser/storage_partition.h"
#include "content/public/browser/weak_document_ptr.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/content_client.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/test_navigation_observer.h"
#include "crypto/sha2.h"
#include "net/base/features.h"
#include "net/dns/mock_host_resolver.h"
#include "net/http/http_status_code.h"
#include "net/test/embedded_test_server/controllable_http_response.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "net/test/embedded_test_server/http_request.h"
#include "net/test/embedded_test_server/http_response.h"
#include "net/test/embedded_test_server/install_default_websocket_handlers.h"
#include "net/test/test_data_directory.h"
#include "services/network/host_resolver.h"
#include "third_party/abseil-cpp/absl/strings/str_format.h"
#include "third_party/blink/public/common/storage_key/storage_key.h"
#include "third_party/blink/public/mojom/service_worker/service_worker_registration_options.mojom.h"

#if !BUILDFLAG(IS_ANDROID)
#include "chrome/browser/renderer_context_menu/render_view_context_menu_test_util.h"
#include "chrome/test/base/ui_test_utils.h"
#endif

#if BUILDFLAG(ENABLE_SPEEDREADER) && !BUILDFLAG(IS_ANDROID)
#include "brave/browser/speedreader/speedreader_service_factory.h"
#include "brave/components/speedreader/speedreader_service.h"  // nogncheck
#include "third_party/blink/public/common/web_preferences/web_preferences.h"
#endif

#if BUILDFLAG(ENABLE_PLAYLIST)
#include "brave/browser/playlist/playlist_service_factory.h"
#include "brave/components/playlist/content/browser/playlist_background_web_contentses.h"
#include "brave/components/playlist/content/browser/playlist_service.h"
#include "brave/components/playlist/core/common/features.h"
#endif  // BUILDFLAG(ENABLE_PLAYLIST)

#if BUILDFLAG(ENABLE_AI_CHAT)
#include "base/functional/bind.h"
#include "base/run_loop.h"
#include "brave/browser/brave_tab_helpers.h"
#include "brave/components/ai_chat/content/browser/associated_url_content.h"
#include "brave/components/ai_chat/core/browser/associated_content_delegate.h"
#endif  // BUILDFLAG(ENABLE_AI_CHAT)

constexpr char kAdBlockTestPage[] = "/blocking.html";

constexpr char kAdBlockEasyListFranceUUID[] =
    "9852EFC4-99E4-4F2D-A915-9C3196C7A1DE";

constexpr char kDefaultAdBlockComponentTest64PublicKey[] =
    "MIIBIjANBgkqhkiG9w0BAQEFAAOCAQ8AMIIBCgKCAQEAtV7Vr69kkvSvu2lhcMDh"
    "j4Jm3FKU1zpUkALaum5719/cccVvGpMKKFyy4WYXsmAfcIONmGO4ThK/q6jkgC5v"
    "8HrkjPOf7HHebKEnsJJucz/Z1t6dq0CE+UA2IWfbGfFM4nJ8AKIv2gqiw2d4ydAs"
    "QcL26uR9IHHrBk/zzkv2jO43Aw2kY3loqRf60THz4pfz5vOtI+BKOw1KHM0+y1Di"
    "Qdk+dZ9r8NRQnpjChQzwhMAkxyrdjT1N7NcfTufiYQTOyiFvxPAC9D7vAzkpGgxU"
    "Ikylk7cYRxqkRGS/AayvfipJ/HOkoBd0yKu1MRk4YcKGd/EahDAhUtd9t4+v33Qv"
    "uwIDAQAB";
constexpr char kRegionalAdBlockComponentTest64PublicKey[] =
    "MIIBIjANBgkqhkiG9w0BAQEFAAOCAQ8AMIIBCgKCAQEAoKYkdDM8vWZXBbDJXTP6"
    "1m9yLuH9iL/TvqAqu1zOd91VJu4bpcCMZjfGPC1g+O+pZrCaFVv5NJeZxGqT6DUB"
    "RZUdXPkGGUC1ebS4LLJbggNQb152LFk8maR0/ItvMOW8eTcV8VFKHk4UrVhPTggf"
    "dU/teuAesUUJnhFchijBtAqO+nJ0wEcksY8ktrIyoNPzMj43a1OVJVXrPFDc+WT/"
    "G8XBq/Y8FbBt+u+7skWQy3lVyRwFjeFu6cXVF4tcc06PNx5yLsbHQtSv8R+h1bWw"
    "ieMF3JB9CZPr+qDKIap+RZUfsraV47QebRi/JA17nbDMlXOmK7mILfFU7Jhjx04F"
    "LwIDAQAB";

using brave_shields::features::kBraveAdblockCnameUncloaking;
using brave_shields::features::kBraveAdblockCollapseBlockedElements;
using brave_shields::features::kBraveAdblockCosmeticFiltering;
using brave_shields::features::kBraveAdblockDefault1pBlocking;
using brave_shields::features::kBraveAdblockProceduralFiltering;
using brave_shields::features::kBraveAdblockScriptletDebugLogs;
using brave_shields::features::kCosmeticFilteringJsPerformance;
using brave_shields::prefs::kAdsBlocked;

namespace {

void WaitForSelectorBlocked(const content::ToRenderFrameHost& target,
                            const std::string& selector) {
  static constexpr char kTemplate[] =
      R"(waitCSSSelector($1, 'display', 'none'))";

  ASSERT_TRUE(
      EvalJs(target, content::JsReplace(kTemplate, selector)).ExtractBool());
}

// Appends an iframe loading `url` to `parent` and waits for it to load.
void AddFrame(const content::ToRenderFrameHost& parent, const GURL& url) {
  ASSERT_TRUE(ExecJs(parent, content::JsReplace(R"(
    new Promise(resolve => {
      const frame = document.createElement('iframe');
      frame.onload = () => resolve(true);
      frame.src = $1;
      document.body.appendChild(frame);
    }))",
                                                url)));
}

// Appends an iframe loading `url` to `parent` with the given `sandbox`
// attribute and waits for it to load.
void AddSandboxedFrame(const content::ToRenderFrameHost& parent,
                       const GURL& url,
                       const std::string& sandbox) {
  ASSERT_TRUE(ExecJs(parent, content::JsReplace(R"(
    new Promise(resolve => {
      const frame = document.createElement('iframe');
      frame.sandbox = $2;
      frame.onload = () => resolve(true);
      frame.src = $1;
      document.body.appendChild(frame);
    }))",
                                                url, sandbox)));
}

// Like `ExpectCspRuleBlockedFrame`, but loads the frame from `url`, which may
// redirect to `host`.
void ExpectCspRuleBlockedFrameAt(content::WebContents* contents,
                                 const GURL& url,
                                 std::string_view host,
                                 bool blocked) {
  content::RenderFrameHost* main_frame = contents->GetPrimaryMainFrame();
  size_t index = 0;
  while (content::ChildFrameAt(main_frame, index)) {
    ++index;
  }
  ASSERT_NO_FATAL_FAILURE(AddFrame(main_frame, url));
  content::RenderFrameHost* frame = content::ChildFrameAt(main_frame, index);
  ASSERT_TRUE(frame);
  ASSERT_EQ(host, frame->GetLastCommittedOrigin()
                      .GetTupleOrPrecursorTupleIfOpaque()
                      .host());
  ASSERT_TRUE(ExecJs(frame, "window.allLoaded"));
  EXPECT_EQ(true, EvalJs(frame, "!!window.loadedNonceScript"));
  EXPECT_EQ(!blocked, EvalJs(frame, "!!window.loadedUnsafeInlineScript"));
}

// Adds a subframe loading csp_rules.html from `host` to the main frame of
// `contents`, and expects a `$csp` rule to have blocked its inline script only
// if `blocked` is true.
void ExpectCspRuleBlockedFrame(net::EmbeddedTestServer* server,
                               content::WebContents* contents,
                               std::string_view host,
                               bool blocked) {
  ExpectCspRuleBlockedFrameAt(contents, server->GetURL(host, "/csp_rules.html"),
                              host, blocked);
}

// Calls `window.open(url)` from `opener` and returns the popup once it loads.
content::WebContents* OpenPopup(const content::ToRenderFrameHost& opener,
                                const std::string& url) {
  content::WebContentsAddedObserver popup_observer;
  EXPECT_TRUE(ExecJs(opener, content::JsReplace("window.open($1)", url)));
  content::WebContents* popup = popup_observer.GetWebContents();
  EXPECT_TRUE(content::WaitForLoadStop(popup));
  return popup;
}

}  // namespace

AdBlockServiceTest::AdBlockServiceTest()
    : https_server_(net::EmbeddedTestServer::Type::TYPE_HTTPS) {
  default_feature_list_.InitWithFeatures(
      {kBraveAdblockCnameUncloaking, kBraveAdblockCollapseBlockedElements,
       brave_shields::features::kBraveAdblockCspRules,
       brave_shields::features::kBraveAdblockCookieListDefault,
       kBraveAdblockCosmeticFiltering, kBraveAdblockProceduralFiltering},
      {});
}
AdBlockServiceTest::~AdBlockServiceTest() = default;

void AdBlockServiceTest::SetUpCommandLine(base::CommandLine* command_line) {
  PlatformBrowserTest::SetUpCommandLine(command_line);
  mock_cert_verifier_.SetUpCommandLine(command_line);
}

void AdBlockServiceTest::SetUpInProcessBrowserTestFixture() {
  PlatformBrowserTest::SetUpInProcessBrowserTestFixture();
  mock_cert_verifier_.SetUpInProcessBrowserTestFixture();
  ad_block_test_helper_ =
      std::make_unique<brave_shields::AdBlockBrowserTestHelper>();
}

void AdBlockServiceTest::SetUpOnMainThread() {
  PlatformBrowserTest::SetUpOnMainThread();
  mock_cert_verifier_.mock_cert_verifier()->set_default_result(net::OK);
  host_resolver()->AddRule("*", "127.0.0.1");
  InitEmbeddedTestServer();
  // Most tests are written for aggressive mode. Individual tests should reset
  // this using `DisableAggressiveMode` if they are testing standard mode
  // behavior.
  brave_shields::SetCosmeticFilteringControlType(
      content_settings(), brave_shields::ControlType::BLOCK, GURL());
}

void AdBlockServiceTest::PreRunTestOnMainThread() {
  PlatformBrowserTest::PreRunTestOnMainThread();
  ASSERT_TRUE(brave_shields::WaitForAdBlockServiceThreads());

  // Wait for the initial engine creation reply to be fully processed on the
  // UI thread. Using the UI-thread flag (set in OnEngineLoaded) instead of the
  // cross-thread histogram avoids a race where RunUntil sees the histogram
  // sample recorded on the background thread but returns before OnEngineLoaded
  // dispatches OnFilterListLoaded on the UI thread, leaving a stale
  // notification that the observer in InstallComponent can catch prematurely.
  ASSERT_TRUE(base::test::RunUntil([&]() {
    return g_brave_browser_process->ad_block_service()
        ->IsFilterListLoadedForTesting(true);
  })) << "Timeout waiting for initial engine creation";

  histogram_tester_.ExpectTotalCount(
      "Brave.Adblock.MakeEngineWithRules.Default", 1);
  InstallDefaultAdBlockComponent();
  // The histogram is recorded on the ad-block background thread before the
  // OnEngineLoaded reply is posted back to the UI thread.  Although the
  // PostTask provides a happens-before guarantee for the reply callback
  // itself, the HistogramTester reads through relaxed-atomic snapshots that
  // may not yet reflect the background write at the exact moment the
  // observer fires.  Poll briefly so slower platforms (especially Windows
  // CI) have time for the sample to become visible.  Count total samples via
  // TotalCount(); GetAllSamples().size() counts distinct buckets, so when both
  // engine builds fall into the same duration bucket it would stay at 1 and
  // this poll would never complete.
  ASSERT_TRUE(base::test::RunUntil([&]() {
    auto samples = histogram_tester_.GetHistogramSamplesSinceCreation(
        "Brave.Adblock.MakeEngineWithRules.Default");
    return samples && samples->TotalCount() >= 2;
  })) << "Timeout waiting for second MakeEngineWithRules histogram sample";
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 0ULL);
}

void AdBlockServiceTest::TearDownOnMainThread() {
  ad_block_test_helper_.reset();
  source_providers_.clear();
  temp_dirs_.clear();
  // Unset the host resolver so as not to interfere with later tests.
  brave::SetAdblockCnameHostResolverForTesting(nullptr);
  PlatformBrowserTest::TearDownOnMainThread();
}

void AdBlockServiceTest::TearDownInProcessBrowserTestFixture() {
  mock_cert_verifier_.TearDownInProcessBrowserTestFixture();
  PlatformBrowserTest::TearDownInProcessBrowserTestFixture();
}

content::WebContents* AdBlockServiceTest::web_contents() {
  return chrome_test_utils::GetActiveWebContents(this);
}

Profile* AdBlockServiceTest::profile() {
  return chrome_test_utils::GetProfile(this);
}

PrefService* AdBlockServiceTest::local_state() {
  return g_browser_process->local_state();
}

HostContentSettingsMap* AdBlockServiceTest::content_settings() {
  return HostContentSettingsMapFactory::GetForProfile(GetProfile());
}

brave_shields::AdBlockComponentServiceManager*
AdBlockServiceTest::component_service_manager() {
  return g_brave_browser_process->ad_block_service()
      ->component_service_manager();
}

void AdBlockServiceTest::AddNewRules(const std::string& rules,
                                     uint8_t permission_mask,
                                     bool first_party_protections) {
  ASSERT_TRUE(brave_shields::WaitForAdBlockServiceThreads());
  auto source_provider = std::make_unique<brave_shields::TestFiltersProvider>(
      rules, first_party_protections, permission_mask);
  brave_shields::AdBlockService* ad_block_service =
      g_brave_browser_process->ad_block_service();
  source_provider->RegisterAsSourceProvider(ad_block_service);
  source_providers_.push_back(std::move(source_provider));

  brave_shields::AdBlockServiceTestObserver observer(ad_block_service);
  observer.Wait(first_party_protections);
}

// Returns the path of the new directory, not the file. Intended for use with
// `OnComponentReady`.
base::FilePath AdBlockServiceTest::MakeFileInTempDir(
    const std::string& name,
    const std::string& contents) {
  base::ScopedAllowBlockingForTesting allow_blocking;

  auto dir = std::make_unique<base::ScopedTempDir>();
  EXPECT_TRUE(dir->CreateUniqueTempDir());
  auto path = dir->GetPath();
  EXPECT_TRUE(base::WriteFile(path.AppendASCII(name), contents));
  temp_dirs_.push_back(std::move(dir));

  return path;
}

// `AdBlockComponentFiltersProvider` deletes outdated component data when a new
// version is installed. This method allows files from the test data directory
// to be used without removing the on-disk source.
//
// Returns the path of the new directory, not the file.
// Intended for use with `OnComponentReady`.
base::FilePath AdBlockServiceTest::MakeTestDataCopy(
    const base::FilePath& source_location) {
  base::ScopedAllowBlockingForTesting allow_blocking;

  auto dir = std::make_unique<base::ScopedTempDir>();
  EXPECT_TRUE(dir->CreateUniqueTempDir());
  auto temp_path = dir->GetPath();

  EXPECT_TRUE(base::CopyDirectory(source_location, temp_path, true));

  temp_dirs_.push_back(std::move(dir));

  return temp_path.Append(source_location.BaseName());
}

void AdBlockServiceTest::UpdateAdBlockResources(const std::string& resources) {
  auto component_path = MakeFileInTempDir("resources.json", resources);

  brave_shields::AdBlockService* service =
      g_brave_browser_process->ad_block_service();

  service->GetDefaultResourceProviderForTesting()->OnComponentReady(
      component_path);
}

void AdBlockServiceTest::UpdateAdBlockInstanceWithRules(
    const std::string& rules) {
  auto component_path = MakeFileInTempDir("list.txt", rules);

  brave_shields::AdBlockService* service =
      g_brave_browser_process->ad_block_service();

  auto& component_providers =
      component_service_manager()->component_filters_providers();

  auto& provider =
      component_providers.at(brave_shields::kDefaultAdblockFiltersListUuid);
  EXPECT_TRUE(provider);
  provider->OnComponentReady(component_path);

  brave_shields::AdBlockServiceTestObserver observer(service);
  observer.WaitForDefault();
}

void AdBlockServiceTest::EnableDeveloperMode(bool enabled) {
  profile()->GetPrefs()->SetBoolean(brave_shields::prefs::kAdBlockDeveloperMode,
                                    enabled);
}

void AdBlockServiceTest::UpdateCustomAdBlockInstanceWithRules(
    const std::string& rules) {
  brave_shields::AdBlockService* ad_block_service =
      g_brave_browser_process->ad_block_service();
  ad_block_service->custom_filters_provider()->UpdateCustomFilters(rules);

  brave_shields::AdBlockServiceTestObserver observer(ad_block_service);
  observer.WaitForAdditional();
}

void AdBlockServiceTest::InitEmbeddedTestServer() {
  base::FilePath test_data_dir = GetTestDataDir();

  https_server_.ServeFilesFromDirectory(test_data_dir);
  content::SetupCrossSiteRedirector(&https_server_);
  ASSERT_TRUE(https_server_.Start());

  embedded_test_server()->ServeFilesFromDirectory(test_data_dir);
  content::SetupCrossSiteRedirector(embedded_test_server());
  ASSERT_TRUE(embedded_test_server()->Start());
}

base::FilePath AdBlockServiceTest::GetTestDataDir() {
  base::ScopedAllowBlockingForTesting allow_blocking;
  return base::PathService::CheckedGet(brave::DIR_TEST_DATA);
}

void AdBlockServiceTest::NavigateToURL(const GURL& url) {
  content::NavigateToURLBlockUntilNavigationsComplete(web_contents(), url, 1,
                                                      true);
}

void AdBlockServiceTest::InstallComponent(
    const brave_shields::FilterListCatalogEntry& catalog_entry) {
  auto* service = g_brave_browser_process->ad_block_service();
  std::vector<brave_shields::FilterListCatalogEntry> filter_list_catalog(
      component_service_manager()->GetFilterListCatalog());
  filter_list_catalog.push_back(catalog_entry);
  component_service_manager()->SetFilterListCatalog(filter_list_catalog);

  if (catalog_entry.default_enabled) {
    base::FilePath test_data_dir = GetTestDataDir();
    auto original_path = test_data_dir.AppendASCII("adblock-components")
                             .AppendASCII(catalog_entry.uuid);
    auto component_path = MakeTestDataCopy(original_path);

    auto& component_providers =
        component_service_manager()->component_filters_providers();

    auto& provider = component_providers.at(catalog_entry.uuid);
    EXPECT_TRUE(provider);
    provider->OnComponentReady(component_path);

    brave_shields::AdBlockServiceTestObserver observer(service);
    observer.Wait(catalog_entry.first_party_protections);
  }
}

void AdBlockServiceTest::InstallDefaultAdBlockComponent() {
  const std::optional<std::vector<uint8_t>> decoded_public_key =
      base::Base64Decode(kDefaultAdBlockComponentTest64PublicKey);
  CHECK(decoded_public_key);
  auto catalog_entry = brave_shields::FilterListCatalogEntry(
      "default", "", "Brave Ad Block Updater", {}, "",
      "Default lists for Brave Browser", true, true, true, 0, {},
      crypto::SHA256Hash(*decoded_public_key));

  InstallComponent(catalog_entry);
}

void AdBlockServiceTest::InstallRegionalAdBlockComponent(
    const std::string& uuid,
    bool enable_list) {
  const std::optional<std::vector<uint8_t>> decoded_public_key =
      base::Base64Decode(kRegionalAdBlockComponentTest64PublicKey);
  CHECK(decoded_public_key);
  auto catalog_entry = brave_shields::FilterListCatalogEntry(
      uuid, "https://easylist-downloads.adblockplus.org/liste_fr.txt",
      "EasyList Liste FR", {"fr"}, "https://forums.lanik.us/viewforum.php?f=91",
      "Removes advertisements from French websites", false, enable_list, false,
      0, {}, crypto::SHA256Hash(*decoded_public_key));

  InstallComponent(catalog_entry);
}

void AdBlockServiceTest::SetSubscriptionIntervals() {
  auto initial_delay = base::Seconds(2);
  auto retry_interval = base::Seconds(2);

  auto* ad_block_service = g_brave_browser_process->ad_block_service();
  auto* subscription_service_manager =
      ad_block_service->subscription_service_manager();

  subscription_service_manager->SetUpdateIntervalsForTesting(&initial_delay,
                                                             &retry_interval);
}

void AdBlockServiceTest::ShieldsDown(const GURL& url) {
  brave_shields::SetBraveShieldsEnabled(content_settings(), false, url);
}

void AdBlockServiceTest::DisableAggressiveMode() {
  brave_shields::SetCosmeticFilteringControlType(
      content_settings(), brave_shields::ControlType::BLOCK_THIRD_PARTY,
      GURL());
}

// Load a page with an ad image, and make sure it is blocked.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, AdsGetBlockedByDefaultBlocker) {
  GURL url = embedded_test_server()->GetURL(kAdBlockTestPage);
  NavigateToURL(url);
  content::WebContents* contents = web_contents();

  ASSERT_EQ(true, EvalJs(contents,
                         "setExpectations(0, 1, 0, 0);"
                         "addImage('ad_banner.png')"));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 1ULL);
}

// Under content's `kSubresourceLoaderProxyTaskQueue`, Brave's proxy handles a
// main frame's subresource requests on a high-priority queue, which a
// committing document's factory only starts once its navigation finishes.
class AdBlockServiceSubresourceTaskQueueTest : public AdBlockServiceTest {
 public:
  AdBlockServiceSubresourceTaskQueueTest() {
    feature_list_.InitAndEnableFeature(
        features::kSubresourceLoaderProxyTaskQueue);
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

// The ad in the page's markup is requested as the document commits, so it is
// among the first requests the deferred queue runs.
IN_PROC_BROWSER_TEST_F(AdBlockServiceSubresourceTaskQueueTest,
                       AdInMarkupGetsBlocked) {
  UpdateAdBlockInstanceWithRules("*ad_banner.png");

  NavigateToURL(embedded_test_server()->GetURL("/ad_banner_in_markup.html"));
  content::WebContents* contents = web_contents();

  EXPECT_EQ(0, EvalJs(contents, "document.getElementById('ad').naturalWidth"));
  EXPECT_NE(0,
            EvalJs(contents, "document.getElementById('logo').naturalWidth"));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 1ULL);
}

class AdBlockServiceEarlyHintsTest : public AdBlockServiceTest {
 public:
  AdBlockServiceEarlyHintsTest() {
    feature_list_.InitAndEnableFeature(
        net::features::kEnableEarlyHintsOnHttp11);
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

IN_PROC_BROWSER_TEST_F(AdBlockServiceEarlyHintsTest,
                       EarlyHintsDoNotStartPreloadsOrPreconnects) {
  // The server is destroyed before the counter its handler accesses.
  std::atomic<int> blocked_resource_requests{0};
  net::EmbeddedTestServer server;
  net::test_server::ControllableHttpResponse page_response(&server,
                                                           "/early-hints.html");
  server.RegisterRequestHandler(base::BindLambdaForTesting(
      [&](const net::test_server::HttpRequest& request)
          -> std::unique_ptr<net::test_server::HttpResponse> {
        auto response = std::make_unique<net::test_server::BasicHttpResponse>();
        if (request.relative_url == "/early-hints-blocked.js") {
          ++blocked_resource_requests;
          response->set_content_type("application/javascript");
          response->set_content("/* blocked resource */");
          response->AddCustomHeader("Cache-Control", "public, max-age=3600");
          return response;
        }
        if (request.relative_url == "/normal.html") {
          response->set_content_type("text/html");
          response->set_content("<!doctype html><title>Control</title>");
          return response;
        }
        return nullptr;
      }));
  ASSERT_TRUE(server.Start());
  const GURL blocked_url = server.GetURL("b.test", "/early-hints-blocked.js");
  // Match every resource type, including Early Hints generic subresources.
  UpdateCustomAdBlockInstanceWithRules("|" + blocked_url.spec() +
                                       "|$important");

  ASSERT_TRUE(content::NavigateToURL(web_contents(),
                                     server.GetURL("a.test", "/normal.html")));
  const std::string fetch_resource = content::JsReplace(R"(
    fetch($1, {mode: 'no-cors'}).then(() => 'loaded', () => 'blocked')
  )",
                                                        blocked_url);
  ASSERT_EQ("blocked", EvalJs(web_contents(), fetch_resource,
                              content::EXECUTE_SCRIPT_DEFAULT_OPTIONS,
                              ISOLATED_WORLD_ID_BRAVE_INTERNAL));
  ASSERT_EQ(0, blocked_resource_requests.load());
  ASSERT_EQ(1ULL, profile()->GetPrefs()->GetUint64(kAdsBlocked));

  content::TestNavigationObserver navigation(web_contents());
  ASSERT_TRUE(content::BeginNavigateToURLFromRenderer(
      web_contents(), server.GetURL("a.test", "/early-hints.html")));
  page_response.WaitForRequest();
  page_response.Send("HTTP/1.1 103 Early Hints\r\nLink: <" +
                     blocked_url.spec() + ">; rel=preload; as=script\r\n" +
                     "Link: <" + server.GetURL("b.test", "/").spec() +
                     ">; rel=preconnect\r\n\r\n");
  // Only the 103 response refers to the blocked resource.
  page_response.Send(net::HTTP_OK, "text/html",
                     "<!doctype html><title>Early Hints</title>");
  page_response.Done();
  navigation.Wait();
  ASSERT_TRUE(navigation.last_navigation_succeeded());

  // NavigationEarlyHintsTest.Basic checks these when hints are processed.
  // They are recorded before commit, so zero samples verifies suppression
  // without waiting for speculative requests to reach the server.
  histogram_tester_.ExpectTotalCount(
      "Navigation.EarlyHints.WillStartRequestToEarlyHintsTime", 0);
  histogram_tester_.ExpectTotalCount(
      "Navigation.EarlyHints.EarlyHintsToResponseStartTime", 0);
  EXPECT_EQ(0, blocked_resource_requests.load());

  EXPECT_EQ("blocked", EvalJs(web_contents(), fetch_resource,
                              content::EXECUTE_SCRIPT_DEFAULT_OPTIONS,
                              ISOLATED_WORLD_ID_BRAVE_INTERNAL));
  EXPECT_EQ(0, blocked_resource_requests.load());
}

// Load a page with an image which is not an ad, and make sure it is NOT
// blocked by custom filters.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest,
                       NotAdsDoNotGetBlockedByCustomBlocker) {
  UpdateCustomAdBlockInstanceWithRules("*ad_banner.png");

  GURL url = embedded_test_server()->GetURL(kAdBlockTestPage);
  NavigateToURL(url);
  content::WebContents* contents = web_contents();

  ASSERT_EQ(true, EvalJs(contents,
                         "setExpectations(1, 0, 0, 0);"
                         "addImage('logo.png')"));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 0ULL);
}

// Load a page with an ad image, and make sure it is blocked by custom
// filters.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, AdsGetBlockedByCustomBlocker) {
  UpdateAdBlockInstanceWithRules("");

  UpdateCustomAdBlockInstanceWithRules("*ad_banner.png");

  GURL url = embedded_test_server()->GetURL(kAdBlockTestPage);
  NavigateToURL(url);
  content::WebContents* contents = web_contents();

  EXPECT_EQ(true, EvalJs(contents,
                         "setExpectations(0, 1, 0, 0);"
                         "addImage('ad_banner.png')"));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 1ULL);
}

// Load a page with an ad image, with a corresponding exception installed in
// the custom filters, and make sure it is not blocked.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, DefaultBlockCustomException) {
  UpdateAdBlockInstanceWithRules("*ad_banner.png");
  UpdateCustomAdBlockInstanceWithRules("@@ad_banner.png");

  GURL url = embedded_test_server()->GetURL(kAdBlockTestPage);
  NavigateToURL(url);
  content::WebContents* contents = web_contents();

  EXPECT_EQ(true, EvalJs(contents,
                         "setExpectations(1, 0, 0, 0);"
                         "addImage('ad_banner.png')"));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 0ULL);
}

// Load a page with an image blocked by custom filters, with a corresponding
// exception installed in the default filters, and make sure it is not blocked.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, CustomBlockDefaultException) {
  UpdateAdBlockInstanceWithRules("@@ad_banner.png");
  UpdateCustomAdBlockInstanceWithRules("*ad_banner.png");

  GURL url = embedded_test_server()->GetURL(kAdBlockTestPage);
  NavigateToURL(url);
  content::WebContents* contents = web_contents();

  ASSERT_EQ(true, EvalJs(contents,
                         "setExpectations(1, 0, 0, 0);"
                         "addImage('ad_banner.png')"));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 0ULL);
}

// Load a page with an image blocked by custom filters, with a corresponding
// exception installed in the default filters, and make sure it is not blocked.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest,
                       CustomBlockDefaultExceptionStandardMode) {
  DisableAggressiveMode();

  UpdateAdBlockInstanceWithRules("@@ad_banner.png");
  UpdateCustomAdBlockInstanceWithRules("*ad_banner.png");

  GURL url = embedded_test_server()->GetURL(kAdBlockTestPage);
  NavigateToURL(url);
  content::WebContents* contents = web_contents();

  ASSERT_EQ(true, EvalJs(contents,
                         "setExpectations(1, 0, 0, 0);"
                         "addImage('ad_banner.png')"));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 0ULL);
}

// Load a page with an image which is not an ad, and make sure it is NOT
// blocked.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest,
                       NotAdsDoNotGetBlockedByDefaultBlocker) {
  GURL url = embedded_test_server()->GetURL(kAdBlockTestPage);
  NavigateToURL(url);
  content::WebContents* contents = web_contents();

  ASSERT_EQ(true, EvalJs(contents,
                         "setExpectations(1, 0, 0, 0);"
                         "addImage('logo.png')"));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 0ULL);
}

// The test verifies the number of expected engine updating during normal
// startup.
// Warning: each engine updating is a CPU-heavy thing and degrades startup
// performance.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, DefaultStartupWithCookieList) {
  // The empty ruleset building until the components are loaded.
  // TODO(matuchin): remove that excessive work.
  histogram_tester_.ExpectTotalCount(
      "Brave.Adblock.MakeEngineWithRules.Default", 2);
  histogram_tester_.ExpectTotalCount(
      "Brave.Adblock.MakeEngineWithRules.Additional", 1);

  // Loads the default list first, then the additional cookie list.
  InstallRegionalAdBlockComponent(brave_shields::kCookieListUuid, true);

  // Only one new rebuild is expected. Loading the extra list must not
  // trigger another rebuilding of the default engine and vice versa.
  histogram_tester_.ExpectTotalCount(
      "Brave.Adblock.MakeEngineWithRules.Default", 2);
  histogram_tester_.ExpectTotalCount(
      "Brave.Adblock.MakeEngineWithRules.Additional", 2);
}

// Load a page with an ad image, and make sure it is blocked by a filter from a
// regional list component.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, AdsGetBlockedByRegionalBlocker) {
  g_browser_process->SetApplicationLocale("fr");
  ASSERT_STREQ(g_browser_process->GetApplicationLocale().c_str(), "fr");

  InstallRegionalAdBlockComponent(kAdBlockEasyListFranceUUID);

  GURL url = embedded_test_server()->GetURL(kAdBlockTestPage);
  NavigateToURL(url);
  content::WebContents* contents = web_contents();

  ASSERT_EQ(true, EvalJs(contents,
                         "setExpectations(0, 1, 0, 0);"
                         "addImage('ad_fr.png')"));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 1ULL);
}

// Load a page with an image which is not an ad, and make sure it is
// NOT blocked by a filter from a regional list.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest,
                       NotAdsDoNotGetBlockedByRegionalBlocker) {
  g_browser_process->SetApplicationLocale("fr");
  ASSERT_STREQ(g_browser_process->GetApplicationLocale().c_str(), "fr");

  InstallRegionalAdBlockComponent(kAdBlockEasyListFranceUUID);

  GURL url = embedded_test_server()->GetURL(kAdBlockTestPage);
  NavigateToURL(url);
  content::WebContents* contents = web_contents();

  ASSERT_EQ(true, EvalJs(contents,
                         "setExpectations(1, 0, 0, 0);"
                         "addImage('logo.png')"));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 0ULL);
}

// Load a page with several of the same adblocked xhr requests, it should only
// count 1.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, TwoSameAdsGetCountedAsOne) {
  GURL url = embedded_test_server()->GetURL(kAdBlockTestPage);
  NavigateToURL(url);
  content::WebContents* contents = web_contents();

  ASSERT_EQ(true, EvalJs(contents,
                         "setExpectations(0, 0, 0, 1);"
                         "xhr('adbanner.js')"));
  ASSERT_EQ(true, EvalJs(contents,
                         "setExpectations(0, 0, 1, 1);"
                         "xhr('normal.js')"));
  ASSERT_EQ(true, EvalJs(contents,
                         "setExpectations(0, 0, 1, 2);"
                         "xhr('adbanner.js')"));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 1ULL);
}

// Load a page with different adblocked xhr requests, it should count each.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, TwoDiffAdsGetCountedAsTwo) {
  GURL url = embedded_test_server()->GetURL(kAdBlockTestPage);
  NavigateToURL(url);
  content::WebContents* contents = web_contents();

  ASSERT_EQ(true, EvalJs(contents,
                         "setExpectations(0, 0, 0, 1);"
                         "xhr('adbanner.js?1')"));
  ASSERT_EQ(true, EvalJs(contents,
                         "setExpectations(0, 0, 1, 1);"
                         "xhr('normal.js')"));
  ASSERT_EQ(true, EvalJs(contents,
                         "setExpectations(0, 0, 1, 2);"
                         "xhr('adbanner.js?2')"));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 2ULL);
}

// New tab continues to count blocking the same resource
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, NewTabContinuesToBlock) {
  GURL url = embedded_test_server()->GetURL(kAdBlockTestPage);
  NavigateToURL(url);
  content::WebContents* contents = web_contents();

  ASSERT_EQ(true, EvalJs(contents,
                         "setExpectations(0, 0, 0, 1);"
                         "xhr('adbanner.js')"));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 1ULL);

  NavigateToURL(url);
  contents = web_contents();

  ASSERT_EQ(true, EvalJs(contents,
                         "setExpectations(0, 0, 0, 1);"
                         "xhr('adbanner.js')"));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 2ULL);

  NavigateToURL(url);
}

// XHRs and ads in a cross-site iframe are blocked as well.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, SubFrame) {
  GURL url = embedded_test_server()->GetURL("a.com", "/iframe_blocking.html");
  NavigateToURL(url);
  content::WebContents* contents = web_contents();

  ASSERT_EQ(true, EvalJs(ChildFrameAt(contents, 0),
                         "setExpectations(0, 0, 0, 1);"
                         "xhr('adbanner.js?1')"));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 1ULL);

  // Check also an explicit request for a script since it is a common real-world
  // scenario.
  ASSERT_EQ(true, EvalJs(ChildFrameAt(contents, 0),
                         R"(
                           new Promise(function (resolve, reject) {
                             var s = document.createElement('script');
                             s.onload = reject;
                             s.onerror = () => resolve(true);
                             s.src = 'adbanner.js?2';
                             document.head.appendChild(s);
                           })
                         )"));
  // The count is updated before the blocked request fails, so it is final once
  // `onerror` has resolved the promise.
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 2ULL);
}

// Checks nothing is blocked if shields are off.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, SubFrameShieldsOff) {
  GURL url = embedded_test_server()->GetURL("a.com", "/iframe_blocking.html");

  brave_shields::SetBraveShieldsEnabled(content_settings(), false, url);

  NavigateToURL(url);
  content::WebContents* contents = web_contents();

  EXPECT_EQ(true, EvalJs(ChildFrameAt(contents, 0),
                         "setExpectations(0, 0, 1, 0);"
                         "xhr('adbanner.js?1')"));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 0ULL);

  // Check also an explicit request for a script since it is a common real-world
  // scenario.
  EXPECT_EQ(true, EvalJs(ChildFrameAt(contents, 0),
                         R"(
                           new Promise(function (resolve, reject) {
                             var s = document.createElement('script');
                             s.onload = () => resolve(true);
                             s.onerror = reject;
                             s.src = 'adbanner.js?2';
                             document.head.appendChild(s);
                           })
                         )"));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 0ULL);
  brave_shields::SetBraveShieldsEnabled(content_settings(), true, url);
}

// Requests made by a service worker should be blocked as well.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, ServiceWorkerRequest) {
  UpdateAdBlockInstanceWithRules("adbanner.js");

  GURL url = embedded_test_server()->GetURL(kAdBlockTestPage);
  NavigateToURL(url);
  content::WebContents* contents = web_contents();

  ASSERT_EQ(true, EvalJs(contents,
                         "setExpectations(0, 0, 0, 1);"
                         "installBlockingServiceWorker()"));
  // https://github.com/brave/brave-browser/issues/14087
  // EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 1ULL);
}

// A service worker request should use the controlling page's Shields setting.
// Regression test for https://github.com/brave/brave-browser/issues/57535.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, ServiceWorkerRequestShieldsOff) {
  UpdateAdBlockInstanceWithRules("adbanner.js");

  const GURL url = embedded_test_server()->GetURL(kAdBlockTestPage);
  brave_shields::SetBraveShieldsEnabled(content_settings(), false, url);
  NavigateToURL(url);

  ASSERT_EQ(true, EvalJs(web_contents(),
                         "setExpectations(0, 0, 1, 0);"
                         "installBlockingServiceWorker()"));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 0ULL);
}

// See crbug.com/1372291.
#if BUILDFLAG(IS_ANDROID)
#define MAYBE_WebSocketBlocking DISABLED_WebSocketBlocking
#else
#define MAYBE_WebSocketBlocking WebSocketBlocking
#endif

IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, MAYBE_WebSocketBlocking) {
  UpdateAdBlockInstanceWithRules("*$websocket");

  net::EmbeddedTestServer ws_server(net::EmbeddedTestServer::TYPE_HTTPS);
  net::test_server::InstallDefaultWebSocketHandlers(&ws_server);
  ASSERT_TRUE(ws_server.Start());

  GURL url = embedded_test_server()->GetURL(kAdBlockTestPage);
  NavigateToURL(url);
  content::WebContents* contents = web_contents();

  GURL ws_url =
      net::test_server::GetWebSocketURL(ws_server, "/echo-with-no-extension");

  EXPECT_EQ(false,
            EvalJs(contents, content::JsReplace("checkWebsocketConnection($1)",
                                                ws_url.spec())));
}

// See crbug.com/1372291.
#if BUILDFLAG(IS_ANDROID)
#define MAYBE_SharedWorkerWebSocketBlocking \
  DISABLED_SharedWorkerWebSocketBlocking
#define MAYBE_ServiceWorkerWebSocketBlocking \
  DISABLED_ServiceWorkerWebSocketBlocking
#define MAYBE_SharedWorkerWebSocketAllowed DISABLED_SharedWorkerWebSocketAllowed
#define MAYBE_ServiceWorkerWebSocketAllowed \
  DISABLED_ServiceWorkerWebSocketAllowed
#else
#define MAYBE_SharedWorkerWebSocketBlocking SharedWorkerWebSocketBlocking
#define MAYBE_ServiceWorkerWebSocketBlocking ServiceWorkerWebSocketBlocking
#define MAYBE_SharedWorkerWebSocketAllowed SharedWorkerWebSocketAllowed
#define MAYBE_ServiceWorkerWebSocketAllowed ServiceWorkerWebSocketAllowed
#endif

IN_PROC_BROWSER_TEST_F(AdBlockServiceTest,
                       MAYBE_SharedWorkerWebSocketBlocking) {
  UpdateAdBlockInstanceWithRules("*$websocket");

  net::EmbeddedTestServer ws_server(net::EmbeddedTestServer::TYPE_HTTPS);
  net::test_server::InstallDefaultWebSocketHandlers(&ws_server);
  ASSERT_TRUE(ws_server.Start());

  GURL url = embedded_test_server()->GetURL(kAdBlockTestPage);
  NavigateToURL(url);
  content::WebContents* contents = web_contents();

  GURL ws_url =
      net::test_server::GetWebSocketURL(ws_server, "/echo-with-no-extension");

  EXPECT_EQ(false,
            EvalJs(contents, content::JsReplace(
                                 "checkSharedWorkerWebsocketConnection($1)",
                                 ws_url.spec())));
}

// Counterpart to SharedWorkerWebSocketBlocking: with a rule that does not match
// the WebSocket, a shared worker's WebSocket must still be allowed to connect.
// This guards against a regression where WillInterceptWebSocket (which now
// returns true for frameless handshakes) wrongly blocks connections that should
// succeed.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, MAYBE_SharedWorkerWebSocketAllowed) {
  // A $websocket rule that does not match the test WebSocket URL
  // (/echo-with-no-extension), so the connection should be allowed.
  UpdateAdBlockInstanceWithRules("does-not-match-this-websocket$websocket");

  net::EmbeddedTestServer ws_server(net::EmbeddedTestServer::TYPE_HTTPS);
  net::test_server::InstallDefaultWebSocketHandlers(&ws_server);
  ASSERT_TRUE(ws_server.Start());

  GURL url = embedded_test_server()->GetURL(kAdBlockTestPage);
  NavigateToURL(url);
  content::WebContents* contents = web_contents();

  GURL ws_url =
      net::test_server::GetWebSocketURL(ws_server, "/echo-with-no-extension");

  EXPECT_EQ(true,
            EvalJs(contents, content::JsReplace(
                                 "checkSharedWorkerWebsocketConnection($1)",
                                 ws_url.spec())));
}

IN_PROC_BROWSER_TEST_F(AdBlockServiceTest,
                       MAYBE_ServiceWorkerWebSocketBlocking) {
  UpdateAdBlockInstanceWithRules("*$websocket");

  net::EmbeddedTestServer ws_server(net::EmbeddedTestServer::TYPE_HTTPS);
  net::test_server::InstallDefaultWebSocketHandlers(&ws_server);
  ASSERT_TRUE(ws_server.Start());

  GURL url = embedded_test_server()->GetURL(kAdBlockTestPage);
  NavigateToURL(url);
  content::WebContents* contents = web_contents();

  GURL ws_url =
      net::test_server::GetWebSocketURL(ws_server, "/echo-with-no-extension");

  EXPECT_EQ(false,
            EvalJs(contents, content::JsReplace(
                                 "checkServiceWorkerWebsocketConnection($1)",
                                 ws_url.spec())));
}

// Counterpart to ServiceWorkerWebSocketBlocking: with a rule that does not
// match the WebSocket, a service worker's WebSocket must still be allowed to
// connect.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest,
                       MAYBE_ServiceWorkerWebSocketAllowed) {
  // A $websocket rule that does not match the test WebSocket URL
  // (/echo-with-no-extension), so the connection should be allowed.
  UpdateAdBlockInstanceWithRules("does-not-match-this-websocket$websocket");

  net::EmbeddedTestServer ws_server(net::EmbeddedTestServer::TYPE_HTTPS);
  net::test_server::InstallDefaultWebSocketHandlers(&ws_server);
  ASSERT_TRUE(ws_server.Start());

  GURL url = embedded_test_server()->GetURL(kAdBlockTestPage);
  NavigateToURL(url);
  content::WebContents* contents = web_contents();

  GURL ws_url =
      net::test_server::GetWebSocketURL(ws_server, "/echo-with-no-extension");

  EXPECT_EQ(true,
            EvalJs(contents, content::JsReplace(
                                 "checkServiceWorkerWebsocketConnection($1)",
                                 ws_url.spec())));
}

// Load a page with an ad image which is matched by a filter in the additional
// engine, but make sure it is saved by an exception in the default engine.
// This test is the same as AdsGetBlockedByRegionalBlocker except for at the
// start it adds an exception rule to the default engine.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest,
                       ExceptionAdsAreAllowedAcrossClients) {
  g_browser_process->SetApplicationLocale("fr");
  ASSERT_STREQ(g_browser_process->GetApplicationLocale().c_str(), "fr");

  InstallRegionalAdBlockComponent(kAdBlockEasyListFranceUUID);
  UpdateAdBlockInstanceWithRules("*ad_fr*\n@@*ad_fr.png*");

  GURL url = embedded_test_server()->GetURL(kAdBlockTestPage);
  NavigateToURL(url);
  content::WebContents* contents = web_contents();
  ASSERT_EQ(true, EvalJs(contents,
                         "setExpectations(1, 0, 0, 0);"
                         "addImage('ad_fr.png')"));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 0ULL);
}

// Make sure the third-party flag is passed into the ad-block library properly
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, AdBlockThirdPartyWorksByETLDP1) {
  UpdateAdBlockInstanceWithRules("||a.com$third-party");

  GURL tab_url = embedded_test_server()->GetURL("test.a.com", kAdBlockTestPage);
  GURL resource_url =
      embedded_test_server()->GetURL("test2.a.com", "/logo.png");
  NavigateToURL(tab_url);
  content::WebContents* contents = web_contents();
  ASSERT_EQ(true,
            EvalJs(contents, content::JsReplace("setExpectations(1, 0, 0, 0);"
                                                "addImage($1)",
                                                resource_url.spec())));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 0ULL);
}

// Make sure the third-party flag is passed into the ad-block library properly
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest,
                       AdBlockThirdPartyWorksForThirdPartyHost) {
  UpdateAdBlockInstanceWithRules("||a.com$third-party");
  GURL tab_url = embedded_test_server()->GetURL("b.com", kAdBlockTestPage);
  GURL resource_url = embedded_test_server()->GetURL("a.com", "/logo.png");
  NavigateToURL(tab_url);
  content::WebContents* contents = web_contents();
  ASSERT_EQ(true,
            EvalJs(contents, content::JsReplace("setExpectations(0, 1, 0, 0);"
                                                "addImage($1)",
                                                resource_url.spec())));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 1ULL);
}

// A test observer that allows blocking waits for the
// AdBlockSubscriptionServiceManager to update the status of any registered
// subscriptions.
class TestAdBlockSubscriptionServiceManagerObserver
    : public brave_shields::AdBlockSubscriptionServiceManagerObserver {
 public:
  // Constructs a TestAdBlockSubscriptionServiceManagerObserver which will
  // observe |sub_service_manager| for updates to the status of any registered
  // subscriptions.
  explicit TestAdBlockSubscriptionServiceManagerObserver(
      brave_shields::AdBlockSubscriptionServiceManager* sub_service_manager)
      : sub_service_manager_(sub_service_manager) {
    sub_service_manager_->AddObserver(this);
  }
  ~TestAdBlockSubscriptionServiceManagerObserver() override {
    sub_service_manager_->RemoveObserver(this);
  }

  TestAdBlockSubscriptionServiceManagerObserver(
      const TestAdBlockSubscriptionServiceManagerObserver& other) = delete;
  TestAdBlockSubscriptionServiceManagerObserver& operator=(
      const TestAdBlockSubscriptionServiceManagerObserver& other) = delete;

  // Waits for the notification from the subscription service manager to happen.
  void Wait() { run_loop_.Run(); }

 private:
  void OnServiceUpdateEvent() override { run_loop_.Quit(); }

  base::RunLoop run_loop_;
  raw_ptr<brave_shields::AdBlockSubscriptionServiceManager>
      sub_service_manager_ = nullptr;
};

// Make sure a list added as a custom subscription works correctly
// The download in this test fails intermittently with a network error code,
// although it doesn't seem to occur in real usage.
// TODO(https://github.com/brave/brave-browser/issues/33506)
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest,
                       DISABLED_SubscribeToCustomSubscription) {
  GURL subscription_url =
      embedded_test_server()->GetURL("lists.com", "/list.txt");
  GURL tab_url = embedded_test_server()->GetURL("b.com", kAdBlockTestPage);
  GURL resource_url = embedded_test_server()->GetURL("b.com", "/logo.png");

  SetSubscriptionIntervals();

  auto* sub_service_manager = g_brave_browser_process->ad_block_service()
                                  ->subscription_service_manager();

  ASSERT_EQ(sub_service_manager->GetSubscriptions().size(), 0ULL);

  // Create a new subscription
  sub_service_manager->CreateSubscription(subscription_url);

  // Ensure the subscription is registered correctly
  {
    const auto subscriptions = sub_service_manager->GetSubscriptions();
    ASSERT_EQ(subscriptions.size(), 1ULL);
    ASSERT_EQ(subscriptions[0].subscription_url, subscription_url);
    ASSERT_EQ(subscriptions[0].last_update_attempt, base::Time());
    ASSERT_EQ(subscriptions[0].last_successful_update_attempt, base::Time());
    ASSERT_EQ(subscriptions[0].enabled, true);
    ASSERT_EQ(subscriptions[0].homepage, std::nullopt);
    ASSERT_EQ(subscriptions[0].expires, 7 * 24);
    ASSERT_EQ(subscriptions[0].title, std::nullopt);
  }

  // Ensure that the subscription gets update attempts, and ultimately is
  // successfully updated. It may fail initially due to the download service
  // not being initialized in time, but this is an expected side effect of
  // using the download service.
  base::Time first_successful_update = base::Time();
  while (first_successful_update == base::Time()) {
    // Wait for the subscription to be updated using an observer
    TestAdBlockSubscriptionServiceManagerObserver sub_observer(
        sub_service_manager);
    sub_observer.Wait();
    ASSERT_TRUE(brave_shields::WaitForAdBlockServiceThreads());

    const auto subscriptions = sub_service_manager->GetSubscriptions();
    ASSERT_EQ(subscriptions.size(), 1ULL);
    ASSERT_EQ(subscriptions[0].subscription_url, subscription_url);
    ASSERT_NE(subscriptions[0].last_update_attempt, base::Time());
    ASSERT_EQ(subscriptions[0].enabled, true);

    if (subscriptions[0].last_successful_update_attempt ==
        subscriptions[0].last_update_attempt) {
      first_successful_update = subscriptions[0].last_successful_update_attempt;
    }
  }

  // Make sure the list is applied during browsing
  NavigateToURL(tab_url);
  content::WebContents* contents = web_contents();
  EXPECT_EQ(true,
            EvalJs(contents, content::JsReplace("setExpectations(0, 0, 0, 1);"
                                                "xhr($1)",
                                                resource_url.spec())));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 1ULL);

  // Disable the list and ensure it is no longer applied
  sub_service_manager->EnableSubscription(subscription_url, false);
  {
    const auto subscriptions = sub_service_manager->GetSubscriptions();
    ASSERT_EQ(subscriptions.size(), 1ULL);
    ASSERT_EQ(subscriptions[0].subscription_url, subscription_url);
    ASSERT_NE(subscriptions[0].last_update_attempt, base::Time());
    ASSERT_EQ(subscriptions[0].last_successful_update_attempt,
              subscriptions[0].last_update_attempt);
    ASSERT_EQ(subscriptions[0].enabled, false);
    ASSERT_EQ(subscriptions[0].homepage, "https://example.com/list.txt");
    ASSERT_EQ(subscriptions[0].expires, 3 * 24);
    ASSERT_EQ(subscriptions[0].title, "Test list");
  }

  EXPECT_EQ(true,
            EvalJs(contents, content::JsReplace("setExpectations(0, 0, 1, 1);"
                                                "xhr($1)",
                                                resource_url.spec())));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 1ULL);

  // Refresh the subscription and ensure that it gets updated
  TestAdBlockSubscriptionServiceManagerObserver sub_observer(
      sub_service_manager);
  sub_service_manager->RefreshSubscription(subscription_url, true);
  sub_observer.Wait();
  {
    const auto subscriptions = sub_service_manager->GetSubscriptions();
    ASSERT_EQ(subscriptions.size(), 1ULL);
    ASSERT_EQ(subscriptions[0].subscription_url, subscription_url);
    ASSERT_GT(subscriptions[0].last_update_attempt, first_successful_update);
    ASSERT_EQ(subscriptions[0].last_successful_update_attempt,
              subscriptions[0].last_update_attempt);
    ASSERT_EQ(subscriptions[0].enabled, false);
  }

  // Remove the list and ensure it is completely gone
  sub_service_manager->DeleteSubscription(subscription_url);
  {
    const auto subscriptions = sub_service_manager->GetSubscriptions();
    ASSERT_EQ(subscriptions.size(), 0ULL);
  }
}

// The subscription observer never fires on Android, for an unknown reason.
#if BUILDFLAG(IS_ANDROID)
#define MAYBE_SubscribeTo404List DISABLED_SubscribeTo404List
#else
#define MAYBE_SubscribeTo404List SubscribeTo404List
#endif

// Make sure the state of a list that cannot be fetched is as expected
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, MAYBE_SubscribeTo404List) {
  GURL subscription_url =
      embedded_test_server()->GetURL("lists.com", "/this/list/does/not/exist");
  GURL tab_url = embedded_test_server()->GetURL("b.com", kAdBlockTestPage);
  GURL resource_url = embedded_test_server()->GetURL("b.com", "/logo.png");

  auto* sub_service_manager = g_brave_browser_process->ad_block_service()
                                  ->subscription_service_manager();

  ASSERT_EQ(sub_service_manager->GetSubscriptions().size(), 0ULL);

  // Register an observer for the subscription service manager
  TestAdBlockSubscriptionServiceManagerObserver sub_observer(
      sub_service_manager);

  // Create a new subscription
  sub_service_manager->CreateSubscription(subscription_url);

  // Ensure the subscription is registered correctly
  {
    const auto subscriptions = sub_service_manager->GetSubscriptions();
    ASSERT_EQ(subscriptions.size(), 1ULL);
    ASSERT_EQ(subscriptions[0].subscription_url, subscription_url);
    ASSERT_EQ(subscriptions[0].last_update_attempt, base::Time());
    ASSERT_EQ(subscriptions[0].last_successful_update_attempt, base::Time());
    ASSERT_EQ(subscriptions[0].enabled, true);
  }

  // Wait for the subscription to be updated for the first time
  sub_observer.Wait();

  // Ensure that the status of the subscription has been updated accordingly
  {
    const auto subscriptions = sub_service_manager->GetSubscriptions();
    ASSERT_EQ(subscriptions.size(), 1ULL);
    ASSERT_EQ(subscriptions[0].subscription_url, subscription_url);
    ASSERT_NE(subscriptions[0].last_update_attempt, base::Time());
    ASSERT_EQ(subscriptions[0].last_successful_update_attempt, base::Time());
    ASSERT_EQ(subscriptions[0].enabled, true);
  }
}

// Make sure that a list cannot be subscribed to twice
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, SubscribeToListUrlTwice) {
  GURL subscription_url =
      embedded_test_server()->GetURL("lists.com", "/this/list/does/not/exist");
  GURL tab_url = embedded_test_server()->GetURL("b.com", kAdBlockTestPage);
  GURL resource_url = embedded_test_server()->GetURL("b.com", "/logo.png");

  auto* sub_service_manager = g_brave_browser_process->ad_block_service()
                                  ->subscription_service_manager();

  ASSERT_EQ(sub_service_manager->GetSubscriptions().size(), 0ULL);

  // Register an observer for the subscription service manager
  TestAdBlockSubscriptionServiceManagerObserver sub_observer(
      sub_service_manager);

  // Create a new subscription
  sub_service_manager->CreateSubscription(subscription_url);

  // Ensure the subscription is registered correctly
  {
    const auto subscriptions = sub_service_manager->GetSubscriptions();
    ASSERT_EQ(subscriptions.size(), 1ULL);
    ASSERT_EQ(subscriptions[0].subscription_url, subscription_url);
    ASSERT_EQ(subscriptions[0].last_update_attempt, base::Time());
    ASSERT_EQ(subscriptions[0].last_successful_update_attempt, base::Time());
    ASSERT_EQ(subscriptions[0].enabled, true);
  }

  // Create a subscription with the same URL again
  sub_service_manager->CreateSubscription(subscription_url);

  // Ensure there's still only the original subscription
  {
    const auto subscriptions = sub_service_manager->GetSubscriptions();
    ASSERT_EQ(subscriptions.size(), 1ULL);
  }
}

// Make sure that CNAME cloaked network requests get blocked correctly and
// issue the correct number of DNS resolutions
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, CnameCloakedRequestsGetBlocked) {
  UpdateAdBlockInstanceWithRules("||cname-cloak-endpoint.tracking.com^");
  GURL tab_url = embedded_test_server()->GetURL("a.com", kAdBlockTestPage);
  GURL direct_resource_url =
      embedded_test_server()->GetURL("a83idbka2e.a.com", "/logo.png");
  GURL chain_resource_url =
      embedded_test_server()->GetURL("b94jeclb3f.a.com", "/logo.png");
  GURL safe_resource_url = embedded_test_server()->GetURL("a.com", "/logo.png");
  GURL bad_resource_url = embedded_test_server()->GetURL(
      "cname-cloak-endpoint.tracking.com", "/logo.png");

  auto inner_resolver = std::make_unique<net::MockHostResolver>();

  const base::flat_set<std::string> kDnsAliasesDirect(
      {"cname-cloak-endpoint.tracking.com"});
  const base::flat_set<std::string> kDnsAliasesChain(
      {"cname-cloak-endpoint.tracking.com",
       "cname-cloak-endpoint.tracking.com.redirectservice.net", "cname.a.com"});
  const base::flat_set<std::string> kDnsAliasesSafe({"assets.cdn.net"});
  inner_resolver->rules()->AddIPLiteralRuleWithDnsAliases(
      "a83idbka2e.a.com", "127.0.0.1", kDnsAliasesDirect);
  inner_resolver->rules()->AddIPLiteralRuleWithDnsAliases(
      "b94jeclb3f.a.com", "127.0.0.1", kDnsAliasesChain);
  inner_resolver->rules()->AddIPLiteralRuleWithDnsAliases("a.com", "127.0.0.1",
                                                          kDnsAliasesSafe);
  inner_resolver->rules()->AddIPLiteralRuleWithDnsAliases(
      "cname-cloak-endpoint.tracking.com", "127.0.0.1",
      /*dns_aliases=*/base::flat_set<std::string>());

  network::HostResolver resolver(inner_resolver.get(), net::NetLog::Get());

  brave::SetAdblockCnameHostResolverForTesting(&resolver);

  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  // Image request to an unblocked first-party endpoint that is CNAME cloaked
  // with 1 alias. The alias has a matching rule, so the request should be
  // blocked.
  ASSERT_EQ(true,
            EvalJs(contents, content::JsReplace("setExpectations(0, 1, 0, 0);"
                                                "addImage($1)",
                                                direct_resource_url.spec())));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 1ULL);
  // Note one resolution for the root document
  ASSERT_TRUE(base::test::RunUntil([&]() {
    return inner_resolver->num_resolve() >= 2ULL;
  })) << "Timeout waiting for DNS resolution count to reach 2";
  ASSERT_EQ(2ULL, inner_resolver->num_resolve());

  // XHR request to an unblocked first-party endpoint that is CNAME cloaked with
  // multiple intermediate aliases. The canonical alias has a matching rule, so
  // the request should be blocked.
  ASSERT_EQ(true,
            EvalJs(contents, content::JsReplace("setExpectations(0, 1, 0, 1);"
                                                "xhr($1)",
                                                chain_resource_url.spec())));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 2ULL);
  ASSERT_TRUE(base::test::RunUntil([&]() {
    return inner_resolver->num_resolve() >= 3ULL;
  })) << "Timeout waiting for DNS resolution count to reach 3";
  ASSERT_EQ(3ULL, inner_resolver->num_resolve());

  // XHR request to an unblocked first-party endpoint that is CNAME cloaked.
  // The canonical alias has no matching rule, so the request should be allowed.
  ASSERT_EQ(true,
            EvalJs(contents, content::JsReplace("setExpectations(0, 1, 1, 1);"
                                                "xhr($1)",
                                                safe_resource_url.spec())));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 2ULL);
  ASSERT_TRUE(base::test::RunUntil([&]() {
    return inner_resolver->num_resolve() >= 4ULL;
  })) << "Timeout waiting for DNS resolution count to reach 4";
  ASSERT_EQ(4ULL, inner_resolver->num_resolve());

  // XHR request directly to a blocked third-party endpoint.
  // The resolver should not be queried for this request.
  ASSERT_EQ(true,
            EvalJs(contents, content::JsReplace("setExpectations(0, 1, 1, 2);"
                                                "xhr($1)",
                                                bad_resource_url.spec())));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 3ULL);
  ASSERT_TRUE(base::test::RunUntil([&]() {
    return inner_resolver->num_resolve() >= 4ULL;
  })) << "Timeout waiting for DNS resolution count to reach 4";
  ASSERT_EQ(4ULL, inner_resolver->num_resolve());
}

// Make sure that an exception for a URL can apply to a blocking decision made
// to its CNAME-uncloaked equivalent.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, CnameCloakedRequestsCanBeExcepted) {
  UpdateAdBlockInstanceWithRules(
      "||cname-cloak-endpoint.tracking.com^\n"
      "@@a.com*/logo.png?unblock^");
  GURL tab_url = embedded_test_server()->GetURL("a.com", kAdBlockTestPage);
  GURL direct_resource_url =
      embedded_test_server()->GetURL("a83idbka2e.a.com", "/logo.png");
  GURL chain_resource_url =
      embedded_test_server()->GetURL("b94jeclb3f.a.com", "/logo.png");
  GURL safe_resource_url = embedded_test_server()->GetURL("a.com", "/logo.png");
  GURL bad_resource_url = embedded_test_server()->GetURL(
      "cname-cloak-endpoint.tracking.com", "/logo.png");
  GURL excepted_resource_url =
      embedded_test_server()->GetURL("a.com", "/logo.png?unblock");

  auto inner_resolver = std::make_unique<net::MockHostResolver>();

  const base::flat_set<std::string> kDnsAliasesDirect(
      {"cname-cloak-endpoint.tracking.com"});
  const base::flat_set<std::string> kDnsAliasesChain(
      {"cname-cloak-endpoint.tracking.com",
       "cname-cloak-endpoint.tracking.com.redirectservice.net", "cname.a.com"});
  const base::flat_set<std::string> kDnsAliasesSafe({"assets.cdn.net"});
  inner_resolver->rules()->AddIPLiteralRuleWithDnsAliases(
      "a83idbka2e.a.com", "127.0.0.1", kDnsAliasesDirect);
  inner_resolver->rules()->AddIPLiteralRuleWithDnsAliases(
      "b94jeclb3f.a.com", "127.0.0.1", kDnsAliasesChain);
  inner_resolver->rules()->AddIPLiteralRuleWithDnsAliases("a.com", "127.0.0.1",
                                                          kDnsAliasesSafe);
  inner_resolver->rules()->AddIPLiteralRuleWithDnsAliases(
      "cname-cloak-endpoint.tracking.com", "127.0.0.1",
      /*dns_aliases=*/base::flat_set<std::string>());

  network::HostResolver resolver(inner_resolver.get(), net::NetLog::Get());

  brave::SetAdblockCnameHostResolverForTesting(&resolver);

  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  // Image request to an unblocked first-party endpoint that is CNAME cloaked
  // with 1 alias. The alias has a matching rule, so the request should be
  // blocked.
  ASSERT_EQ(true,
            EvalJs(contents, content::JsReplace("setExpectations(0, 1, 0, 0);"
                                                "addImage($1)",
                                                direct_resource_url.spec())));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 1ULL);
  // Note one resolution for the root document
  ASSERT_TRUE(base::test::RunUntil([&]() {
    return inner_resolver->num_resolve() >= 2ULL;
  })) << "Timeout waiting for DNS resolution count to reach 2";
  ASSERT_EQ(2ULL, inner_resolver->num_resolve());

  // XHR request to an unblocked first-party endpoint that is CNAME cloaked with
  // multiple intermediate aliases. The canonical alias has a matching rule, so
  // the request should be blocked.
  ASSERT_EQ(true,
            EvalJs(contents, content::JsReplace("setExpectations(0, 1, 0, 1);"
                                                "xhr($1)",
                                                chain_resource_url.spec())));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 2ULL);
  ASSERT_TRUE(base::test::RunUntil([&]() {
    return inner_resolver->num_resolve() >= 3ULL;
  })) << "Timeout waiting for DNS resolution count to reach 3";
  ASSERT_EQ(3ULL, inner_resolver->num_resolve());

  // XHR request to an unblocked first-party endpoint that is CNAME cloaked.
  // The canonical alias has no matching rule, so the request should be allowed.
  ASSERT_EQ(true,
            EvalJs(contents, content::JsReplace("setExpectations(0, 1, 1, 1);"
                                                "xhr($1)",
                                                safe_resource_url.spec())));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 2ULL);
  ASSERT_TRUE(base::test::RunUntil([&]() {
    return inner_resolver->num_resolve() >= 4ULL;
  })) << "Timeout waiting for DNS resolution count to reach 4";
  ASSERT_EQ(4ULL, inner_resolver->num_resolve());

  // XHR request directly to a blocked third-party endpoint.
  // The resolver should not be queried for this request.
  ASSERT_EQ(true,
            EvalJs(contents, content::JsReplace("setExpectations(0, 1, 1, 2);"
                                                "xhr($1)",
                                                bad_resource_url.spec())));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 3ULL);
  ASSERT_TRUE(base::test::RunUntil([&]() {
    return inner_resolver->num_resolve() >= 4ULL;
  })) << "Timeout waiting for DNS resolution count to reach 4";
  ASSERT_EQ(4ULL, inner_resolver->num_resolve());

  // The original URL only matches an exception.
  // The CNAME'd URL only matches a blocking rule.
  // The resolver should be queried for this request, and the resource should
  // not be blocked.
  ASSERT_EQ(true,
            EvalJs(contents, content::JsReplace("setExpectations(0, 1, 2, 2);"
                                                "xhr($1)",
                                                excepted_resource_url.spec())));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 3ULL);
  ASSERT_EQ(5ULL, inner_resolver->num_resolve());
}

// Uses the browser test host resolver instead of
// `SetAdblockCnameHostResolverForTesting`, which bypasses the network context
// lookup that worker requests depend on.
class CnameUncloakingWorkerTest : public AdBlockServiceTest {
 public:
  void SetUpOnMainThread() override {
    host_resolver()->AddIPLiteralRuleWithDnsAliases(
        "a83idbka2e.a.com", "127.0.0.1", {"cname-cloak-endpoint.tracking.com"});
    host_resolver()->AddIPLiteralRuleWithDnsAliases("a.com", "127.0.0.1",
                                                    {"assets.cdn.net"});
    AdBlockServiceTest::SetUpOnMainThread();
  }

 protected:
  // Returns whether a fetch of `host` from the worker that `helper` creates
  // loaded.
  content::EvalJsResult WorkerFetch(const std::string& helper,
                                    std::string_view host) {
    return EvalJs(
        web_contents(),
        content::JsReplace(helper + "($1)",
                           embedded_test_server()->GetURL(host, "/logo.png")));
  }

  void ExpectCloakedFetchBlocked(const std::string& helper) {
    UpdateAdBlockInstanceWithRules("||cname-cloak-endpoint.tracking.com^");
    NavigateToURL(embedded_test_server()->GetURL(kAdBlockTestPage));
    // Positive control: this host's canonical name doesn't match the rule.
    EXPECT_EQ(true, WorkerFetch(helper, "a.com"));
    EXPECT_EQ(false, WorkerFetch(helper, "a83idbka2e.a.com"));
  }
};

// CNAME uncloaking should apply to requests from shared and service workers,
// which have no frame.
// Regression test for https://github.com/brave/brave-browser/issues/61766.
IN_PROC_BROWSER_TEST_F(CnameUncloakingWorkerTest, SharedWorkerRequest) {
  ExpectCloakedFetchBlocked("checkSharedWorkerFetch");
}

IN_PROC_BROWSER_TEST_F(CnameUncloakingWorkerTest, ServiceWorkerRequest) {
  ExpectCloakedFetchBlocked("checkServiceWorkerFetch");
}

// Dedicated worker requests were already uncloaked; this test acts as a
// control.
IN_PROC_BROWSER_TEST_F(CnameUncloakingWorkerTest, DedicatedWorkerRequest) {
  ExpectCloakedFetchBlocked("checkDedicatedWorkerFetch");
}

// `$removeparam` should happen for the original URL, not the CNAME-uncloaked
// one
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, NoRemoveparamOnCnameUncloakedUrl) {
  UpdateCustomAdBlockInstanceWithRules(
      "||frame.com^$subdocument,removeparam=evil\n"
      "||assets.cdn.net^$subdocument,removeparam=test");
  GURL tab_url =
      embedded_test_server()->GetURL("b.com", "/cosmetic_filtering.html");
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  GURL frame_url = embedded_test_server()->GetURL(
      "frame.com", "/cosmetic_frame.html?evil=true&test=true");

  auto inner_resolver = std::make_unique<net::MockHostResolver>();

  const base::flat_set<std::string> kDnsAliases({"assets.cdn.net"});
  inner_resolver->rules()->AddIPLiteralRuleWithDnsAliases(
      "frame.com", "127.0.0.1", kDnsAliases);
  inner_resolver->rules()->AddIPLiteralRuleWithDnsAliases(
      "b.com", "127.0.0.1",
      /*dns_aliases=*/base::flat_set<std::string>());

  network::HostResolver resolver(inner_resolver.get(), net::NetLog::Get());

  brave::SetAdblockCnameHostResolverForTesting(&resolver);
  content::NavigateIframeToURL(contents, "iframe", frame_url);

  ASSERT_EQ(nullptr,
            content::FrameMatchingPredicateOrNullptr(
                contents->GetPrimaryPage(),
                base::BindRepeating(content::FrameHasSourceUrl, frame_url)));

  GURL redirected_frame_url = embedded_test_server()->GetURL(
      "frame.com", "/cosmetic_frame.html?test=true");

  content::RenderFrameHost* inner_frame = content::FrameMatchingPredicate(
      contents->GetPrimaryPage(),
      base::BindRepeating(content::FrameHasSourceUrl, redirected_frame_url));

  ASSERT_EQ("?test=true", EvalJs(inner_frame, "window.location.search"));
}

class CnameUncloakingFlagDisabledTest : public AdBlockServiceTest {
 public:
  CnameUncloakingFlagDisabledTest() {
    feature_list_.InitAndDisableFeature(kBraveAdblockCnameUncloaking);
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

// Make sure that CNAME uncloaking does not occur when the CNAME uncloaking
// flag is disabled.
IN_PROC_BROWSER_TEST_F(CnameUncloakingFlagDisabledTest, NoDnsQueriesIssued) {
  UpdateAdBlockInstanceWithRules("||cname-cloak-endpoint.tracking.com^");
  GURL tab_url = embedded_test_server()->GetURL("a.com", kAdBlockTestPage);
  GURL direct_resource_url =
      embedded_test_server()->GetURL("a83idbka2e.a.com", "/logo.png");
  GURL chain_resource_url =
      embedded_test_server()->GetURL("b94jeclb3f.a.com", "/logo.png");
  GURL safe_resource_url = embedded_test_server()->GetURL("a.com", "/logo.png");
  GURL bad_resource_url = embedded_test_server()->GetURL(
      "cname-cloak-endpoint.tracking.com", "/logo.png");

  auto inner_resolver = std::make_unique<net::MockHostResolver>();

  const base::flat_set<std::string> kDnsAliasesDirect(
      {"cname-cloak-endpoint.tracking.com"});
  const base::flat_set<std::string> kDnsAliasesChain(
      {"cname-cloak-endpoint.tracking.com",
       "cname-cloak-endpoint.tracking.com.redirectservice.net", "cname.a.com"});
  const base::flat_set<std::string> kDnsAliasesSafe({"assets.cdn.net"});
  inner_resolver->rules()->AddIPLiteralRuleWithDnsAliases(
      "a83idbka2e.a.com", "127.0.0.1", kDnsAliasesDirect);
  inner_resolver->rules()->AddIPLiteralRuleWithDnsAliases(
      "b94jeclb3f.a.com", "127.0.0.1", kDnsAliasesChain);
  inner_resolver->rules()->AddIPLiteralRuleWithDnsAliases("a.com", "127.0.0.1",
                                                          kDnsAliasesSafe);
  inner_resolver->rules()->AddIPLiteralRuleWithDnsAliases(
      "cname-cloak-endpoint.tracking.com", "127.0.0.1",
      /*dns_aliases=*/base::flat_set<std::string>());

  network::HostResolver resolver(inner_resolver.get(), net::NetLog::Get());

  brave::SetAdblockCnameHostResolverForTesting(&resolver);

  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  // Image request to an unblocked first-party endpoint that is CNAME cloaked
  // with 1 alias. Nothing should be blocked.
  ASSERT_EQ(true,
            EvalJs(contents, content::JsReplace("setExpectations(1, 0, 0, 0);"
                                                "addImage($1)",
                                                direct_resource_url.spec())));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 0ULL);
  // Note one resolution for the root document
  ASSERT_EQ(0ULL, inner_resolver->num_resolve());

  // Image request to an unblocked first-party endpoint that is CNAME cloaked
  // with multiple intermediate aliases. Nothing should be blocked.
  ASSERT_EQ(true,
            EvalJs(contents, content::JsReplace("setExpectations(2, 0, 0, 0);"
                                                "addImage($1)",
                                                chain_resource_url.spec())));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 0ULL);
  ASSERT_EQ(0ULL, inner_resolver->num_resolve());

  // XHR request to an unblocked first-party endpoint that is CNAME cloaked.
  // Nothing should be blocked.
  ASSERT_EQ(true,
            EvalJs(contents, content::JsReplace("setExpectations(2, 0, 1, 0);"
                                                "xhr($1)",
                                                safe_resource_url.spec())));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 0ULL);
  ASSERT_EQ(0ULL, inner_resolver->num_resolve());

  // XHR request directly to a blocked third-party endpoint. It should be
  // blocked, but the resolver still should not be queried.
  ASSERT_EQ(true,
            EvalJs(contents, content::JsReplace("setExpectations(2, 0, 1, 1);"
                                                "xhr($1)",
                                                bad_resource_url.spec())));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 1ULL);
  ASSERT_EQ(0ULL, inner_resolver->num_resolve());
}

// Load an image from a specific subdomain, and make sure it is blocked.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, BlockNYP) {
  UpdateAdBlockInstanceWithRules("||sp1.nypost.com$third-party");
  GURL tab_url = embedded_test_server()->GetURL("b.com", kAdBlockTestPage);
  GURL resource_url =
      embedded_test_server()->GetURL("sp1.nypost.com", "/logo.png");
  NavigateToURL(tab_url);
  content::WebContents* contents = web_contents();
  ASSERT_EQ(true,
            EvalJs(contents, content::JsReplace("setExpectations(0, 1, 0, 0);"
                                                "addImage($1)",
                                                resource_url.spec())));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 1ULL);
}

// Frame root URL is used for context rather than the tab URL
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, FrameSourceURL) {
  UpdateAdBlockInstanceWithRules("adbanner.js$domain=a.com");
  GURL url = embedded_test_server()->GetURL("a.com", "/iframe_blocking.html");
  NavigateToURL(url);
  content::WebContents* contents = web_contents();

  ASSERT_EQ(true, EvalJs(ChildFrameAt(contents, 0),
                         "setExpectations(0, 0, 1, 0);"
                         "xhr('adbanner.js?1')"));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 0ULL);

  UpdateAdBlockInstanceWithRules("adbanner.js$domain=b.com");
  NavigateToURL(url);
  contents = web_contents();

  ASSERT_EQ(true, EvalJs(ChildFrameAt(contents, 0),
                         "setExpectations(0, 0, 0, 1);"
                         "xhr('adbanner.js?1')"));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 1ULL);
}

// The requests from sandboxed iframes also must be checked by adblock
// even though they have an opaque request_initiator.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, SandboxedIframeRequestsBlocked) {
  UpdateAdBlockInstanceWithRules("adbanner.js");

  NavigateToURL(embedded_test_server()->GetURL("a.com", kAdBlockTestPage));
  ASSERT_EQ(true, EvalJs(web_contents(),
                         "addFrame('/blocking.html', 'allow-scripts')"));

  content::RenderFrameHost* frame = ChildFrameAt(web_contents(), 0);
  ASSERT_TRUE(frame->GetLastCommittedOrigin().opaque());

  EXPECT_EQ(true, EvalJs(frame,
                         "setExpectations(0, 0, 0, 1);"
                         "xhr('adbanner.js')"));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 1ULL);
}

IN_PROC_BROWSER_TEST_F(AdBlockServiceTest,
                       SocialMediaBlockingPrefsToggleLists) {
  // kTwitterEmbedListConstants UUID (enabled by default)
  std::string twitterUuid = "84960ADD-1CC1-419F-81FC-9F116F5205CC";
  InstallRegionalAdBlockComponent(twitterUuid, false);
  // kLinkedInEmbedListConstants UUID (disabled by default)
  std::string linkedInUuid = "FB626316-6CC8-4447-884B-F5A37C29B0AE";
  InstallRegionalAdBlockComponent(linkedInUuid, false);

  {
    EXPECT_TRUE(component_service_manager()->IsFilterListEnabled(twitterUuid));
    EXPECT_FALSE(
        component_service_manager()->IsFilterListEnabled(linkedInUuid));

    const auto lists = component_service_manager()->GetRegionalLists();
    ASSERT_EQ(2UL, lists.size());
    EXPECT_EQ(lists[0].GetDict().FindBool("enabled"), true);
    EXPECT_EQ(lists[1].GetDict().FindBool("enabled"), false);
  }

  // Enable LinkedIn embeds
  {
    local_state()->SetBoolean(brave_shields::prefs::kLinkedInEmbedControlType,
                              true);

    EXPECT_TRUE(component_service_manager()->IsFilterListEnabled(twitterUuid));
    EXPECT_TRUE(component_service_manager()->IsFilterListEnabled(linkedInUuid));

    const auto lists = component_service_manager()->GetRegionalLists();
    ASSERT_EQ(2UL, lists.size());
    EXPECT_EQ(lists[0].GetDict().FindBool("enabled"), true);
    EXPECT_EQ(lists[1].GetDict().FindBool("enabled"), true);
  }

  // Disable Twitter embeds
  {
    local_state()->SetBoolean(brave_shields::prefs::kTwitterEmbedControlType,
                              false);
    brave_shields::WaitForAdBlockServiceThreads();

    EXPECT_FALSE(component_service_manager()->IsFilterListEnabled(twitterUuid));
    EXPECT_TRUE(component_service_manager()->IsFilterListEnabled(linkedInUuid));

    const auto lists = component_service_manager()->GetRegionalLists();
    ASSERT_EQ(2UL, lists.size());
    EXPECT_EQ(lists[0].GetDict().FindBool("enabled"), false);
    EXPECT_EQ(lists[1].GetDict().FindBool("enabled"), true);
  }
}

// Load a page with a blocked image, and make sure it is collapsed.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, CollapseBlockedImage) {
  GURL url = embedded_test_server()->GetURL(kAdBlockTestPage);
  NavigateToURL(url);
  content::WebContents* contents = web_contents();

  EXPECT_EQ(true, EvalJs(contents,
                         "setExpectations(0, 1, 0, 0);"
                         "addImage('ad_banner.png')"));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 1ULL);

  // There is no way for JS to directly tell if an element has been collapsed,
  // but the clientHeight property is zero for collapsed elements and nonzero
  // otherwise.
  EXPECT_EQ(true, EvalJs(contents,
                         "let i = document.getElementsByClassName('adImage');"
                         "i[0].clientHeight === 0"));
}

// Load a page with a blocked iframe, and make sure it is collapsed.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, CollapseBlockedIframe) {
  GURL url = embedded_test_server()->GetURL(kAdBlockTestPage);
  NavigateToURL(url);
  content::WebContents* contents = web_contents();

  EXPECT_EQ(true, EvalJs(contents, "addFrame('ad_banner.png')"));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 1ULL);

  // There is no way for JS to directly tell if an element has been collapsed,
  // but the clientHeight property is zero for collapsed elements and nonzero
  // otherwise.
  EXPECT_EQ(true, EvalJs(contents,
                         "let i = document.getElementsByClassName('adFrame');"
                         "i[0].clientHeight === 0"));
}

class CollapseBlockedElementsFlagDisabledTest : public AdBlockServiceTest {
 public:
  CollapseBlockedElementsFlagDisabledTest() {
    feature_list_.InitAndDisableFeature(kBraveAdblockCollapseBlockedElements);
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

// Load a page with a blocked image, and make sure it is not collapsed.
IN_PROC_BROWSER_TEST_F(CollapseBlockedElementsFlagDisabledTest,
                       DontCollapseBlockedImage) {
  GURL url = embedded_test_server()->GetURL(kAdBlockTestPage);
  NavigateToURL(url);
  content::WebContents* contents = web_contents();

  EXPECT_EQ(true, EvalJs(contents,
                         "setExpectations(0, 1, 0, 0);"
                         "addImage('ad_banner.png')"));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 1ULL);

  // There is no way for JS to directly tell if an element has been collapsed,
  // but the clientHeight property is zero for collapsed elements and nonzero
  // otherwise.
  EXPECT_EQ(true, EvalJs(contents,
                         "let i = document.getElementsByClassName('adImage');"
                         "i[0].clientHeight !== 0"));
}

// Load a page with a blocked iframe, and make sure it is not collapsed.
IN_PROC_BROWSER_TEST_F(CollapseBlockedElementsFlagDisabledTest,
                       DontCollapseBlockedIframe) {
  GURL url = embedded_test_server()->GetURL(kAdBlockTestPage);
  NavigateToURL(url);
  content::WebContents* contents = web_contents();

  EXPECT_EQ(true, EvalJs(contents, "addFrame('ad_banner.png')"));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 1ULL);

  // There is no way for JS to directly tell if an element has been collapsed,
  // but the clientHeight property is zero for collapsed elements and nonzero
  // otherwise.
  EXPECT_EQ(true, EvalJs(contents,
                         "let i = document.getElementsByClassName('adFrame');"
                         "i[0].clientHeight !== 0"));
}

class Default1pBlockingFlagDisabledTest : public AdBlockServiceTest {
 public:
  Default1pBlockingFlagDisabledTest() {
    feature_list_.InitAndDisableFeature(kBraveAdblockDefault1pBlocking);
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

// Load a page with an image from a first party and a third party, which both
// match the same filter in the default engine. Ensure the third-party one is
// blocked while the first-party one is allowed.
IN_PROC_BROWSER_TEST_F(Default1pBlockingFlagDisabledTest, Default1pBlocking) {
  DisableAggressiveMode();
  UpdateAdBlockInstanceWithRules("^ad_banner.png");

  GURL url = embedded_test_server()->GetURL(kAdBlockTestPage);
  NavigateToURL(url);
  content::WebContents* contents = web_contents();

  ASSERT_EQ(true, EvalJs(contents,
                         "setExpectations(1, 0, 0, 0);"
                         "addImage('ad_banner.png')"));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 0ULL);

  ASSERT_EQ(true, EvalJs(contents,
                         "setExpectations(1, 1, 0, 0);"
                         "addImage('https://thirdparty.com/ad_banner.png')"));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 1ULL);
}

// Load a page with an image from a first party and a third party, which both
// match the same filter in the default engine. They should both be blocked on
// special URLs like this one.
IN_PROC_BROWSER_TEST_F(Default1pBlockingFlagDisabledTest, SpecialUrlException) {
  DisableAggressiveMode();
  UpdateAdBlockInstanceWithRules("^ad_banner.png");

  // Must use HTTPS because `youtube.com` is in Chromium's HSTS preload list
  GURL url = https_server_.GetURL("youtube.com", kAdBlockTestPage);
  NavigateToURL(url);
  content::WebContents* contents = web_contents();

  ASSERT_EQ(true, EvalJs(contents,
                         "setExpectations(0, 1, 0, 0);"
                         "addImage('ad_banner.png')"));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 1ULL);

  ASSERT_EQ(true, EvalJs(contents,
                         "setExpectations(0, 2, 0, 0);"
                         "addImage('https://thirdparty.com/ad_banner.png')"));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 2ULL);
}

// Load a page with an image from a first party and a third party, which both
// match the same filter in the default engine. Enable aggressive mode, and
// ensure that both are blocked.
IN_PROC_BROWSER_TEST_F(Default1pBlockingFlagDisabledTest,
                       Aggressive1pBlocking) {
  UpdateAdBlockInstanceWithRules("^ad_banner.png");

  GURL url = embedded_test_server()->GetURL(kAdBlockTestPage);
  NavigateToURL(url);
  content::WebContents* contents = web_contents();

  ASSERT_EQ(true, EvalJs(contents,
                         "setExpectations(0, 1, 0, 0);"
                         "addImage('ad_banner.png')"));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 1ULL);

  ASSERT_EQ(true, EvalJs(contents,
                         "setExpectations(0, 2, 0, 0);"
                         "addImage('https://thirdparty.com/ad_banner.png')"));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 2ULL);
}

// Load a page with an image from a first party and a third party, which both
// match the same filter in the custom filters engine. Ensure that both are
// blocked.
IN_PROC_BROWSER_TEST_F(Default1pBlockingFlagDisabledTest, Custom1pBlocking) {
  DisableAggressiveMode();
  UpdateCustomAdBlockInstanceWithRules("^ad_banner.png");

  GURL url = embedded_test_server()->GetURL(kAdBlockTestPage);
  NavigateToURL(url);
  content::WebContents* contents = web_contents();

  ASSERT_EQ(true, EvalJs(contents,
                         "setExpectations(0, 1, 0, 0);"
                         "addImage('ad_banner.png')"));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 1ULL);

  ASSERT_EQ(true, EvalJs(contents,
                         "setExpectations(0, 2, 0, 0);"
                         "addImage('https://thirdparty.com/ad_banner.png')"));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 2ULL);
}

// Load a page with a script which uses a redirect data URL.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, RedirectRulesAreRespected) {
  UpdateAdBlockResources(R"(
      [
        {
          "name": "noop.js",
          "aliases": ["noopjs"],
          "kind": {
            "mime":"application/javascript"
          },
          "content": "KGZ1bmN0aW9uKCkgewogICAgJ3VzZSBzdHJpY3QnOwp9KSgpOwo="
        }
      ])");
  UpdateAdBlockInstanceWithRules("js_mock_me.js$redirect=noopjs");

  const GURL url =
      embedded_test_server()->GetURL("example.com", kAdBlockTestPage);
  NavigateToURL(url);
  content::WebContents* contents = web_contents();

  const std::string noopjs = "(function() {\\n    \\'use strict\\';\\n})();\\n";
  const GURL resource_url =
      embedded_test_server()->GetURL("example.com", "/js_mock_me.js");
  ASSERT_EQ(true,
            EvalJs(contents, absl::StrFormat("setExpectations(0, 0, 1, 0);"
                                             "xhr_expect_content('%s', '%s');",
                                             resource_url.spec(), noopjs)));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 1ULL);
}

// A redirection should only be applied if there's also a matching blocking
// rule.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, RedirectWithoutBlockIsNoop) {
  std::string resources = R"([{
        "name": "noop.js",
        "aliases": ["noopjs"],
        "kind": {
          "mime":"application/javascript"
        },
        "content": "KGZ1bmN0aW9uKCkgewogICAgJ3VzZSBzdHJpY3QnOwp9KSgpOwo="
      }])";
  UpdateAdBlockResources(resources);
  UpdateAdBlockInstanceWithRules(
      ".js?block=true\n"
      "js_mock_me.js$redirect-rule=noopjs");

  const GURL url =
      embedded_test_server()->GetURL("example.com", kAdBlockTestPage);
  NavigateToURL(url);
  content::WebContents* contents = web_contents();

  const std::string noopjs = "(function() {\\n    \\'use strict\\';\\n})();\\n";
  const GURL resource_url_1 = embedded_test_server()->GetURL(
      "example.com", "/js_mock_me.js?block=true");
  ASSERT_EQ(true,
            EvalJs(contents, absl::StrFormat("setExpectations(0, 0, 1, 0);"
                                             "xhr_expect_content('%s', '%s');",
                                             resource_url_1.spec(), noopjs)));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 1ULL);

  const std::string actual_content = "testing\\n";
  const GURL resource_url_2 =
      embedded_test_server()->GetURL("example.com", "/js_mock_me.js");
  ASSERT_EQ(true, EvalJs(contents, absl::StrFormat(
                                       "setExpectations(0, 0, 2, 0);"
                                       "xhr_expect_content('%s', '%s');",
                                       resource_url_2.spec(), actual_content)));
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 1ULL);
}

std::unique_ptr<net::test_server::HttpResponse> NoParamHandler(
    const net::test_server::HttpRequest& request) {
  const GURL request_url = request.GetURL();

  auto http_response = std::make_unique<net::test_server::BasicHttpResponse>();
  http_response->set_code(net::HttpStatusCode::HTTP_OK);

  // Should not happen, abort test
  CHECK(!request_url.has_query());

  std::string body =
      "<html><head><script>window.success = "
      "true;</script></head><body><p>test</p></body></html>";
  http_response->set_content(body);
  http_response->set_content_type("text/html");
  return http_response;
}

// `$removeparam` should be respected for subresource requests
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, RemoveparamSubresource) {
  UpdateCustomAdBlockInstanceWithRules("*$subdocument,removeparam=evil");

  GURL tab_url =
      embedded_test_server()->GetURL("b.com", "/cosmetic_filtering.html");
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  GURL frame_url = embedded_test_server()->GetURL(
      "frame.com", "/cosmetic_frame.html?evil=true&test=true");
  content::NavigateIframeToURL(contents, "iframe", frame_url);

  ASSERT_EQ(nullptr,
            content::FrameMatchingPredicateOrNullptr(
                contents->GetPrimaryPage(),
                base::BindRepeating(content::FrameHasSourceUrl, frame_url)));

  GURL redirected_frame_url = embedded_test_server()->GetURL(
      "frame.com", "/cosmetic_frame.html?test=true");

  content::RenderFrameHost* inner_frame = content::FrameMatchingPredicate(
      contents->GetPrimaryPage(),
      base::BindRepeating(content::FrameHasSourceUrl, redirected_frame_url));

  ASSERT_EQ("?test=true", EvalJs(inner_frame, "window.location.search"));
}

// ui_test_utils::NavigateToURL isn't available on Android, but
// content::NavigateToURLBlockUntilNavigationsComplete doesn't work with these
// redirected navigations.
#if BUILDFLAG(IS_ANDROID)
#define MAYBE_RemoveparamTopLevelNavigation \
  DISABLED_RemoveparamTopLevelNavigation
#define MAYBE_RemoveparamFromDefaultLists DISABLED_RemoveparamFromDefaultLists
#else  // BUILDFLAG(IS_ANDROID)
#define MAYBE_RemoveparamTopLevelNavigation RemoveparamTopLevelNavigation
#define MAYBE_RemoveparamFromDefaultLists RemoveparamFromDefaultLists
#endif  // BUILDFLAG(IS_ANDROID)

// `$removeparam` should be respected for top-level navigations
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest,
                       MAYBE_RemoveparamTopLevelNavigation) {
  UpdateCustomAdBlockInstanceWithRules("*$document,removeparam=evil");

  dynamic_server_.RegisterRequestHandler(base::BindRepeating(&NoParamHandler));
  ASSERT_TRUE(dynamic_server_.Start());

  GURL original_url = dynamic_server_.GetURL("/?evil=true");
  GURL landing_url = dynamic_server_.GetURL("/");
#if !BUILDFLAG(IS_ANDROID)
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), original_url));
#endif
  content::WebContents* contents = web_contents();
  ASSERT_TRUE(content::WaitForLoadStop(contents));
  EXPECT_EQ(contents->GetLastCommittedURL(), landing_url);

  ASSERT_EQ(true, EvalJs(contents, "window.success"));

  ASSERT_TRUE(dynamic_server_.ShutdownAndWaitUntilComplete());
}

// `$removeparam` should not be activated in default blocking mode
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, DefaultNoRemoveparam) {
  DisableAggressiveMode();

  UpdateAdBlockInstanceWithRules("*$subdocument,removeparam=evil");

  GURL tab_url =
      embedded_test_server()->GetURL("b.com", "/cosmetic_filtering.html");
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  GURL frame_url = embedded_test_server()->GetURL(
      "frame.com", "/cosmetic_frame.html?evil=true&test=true");
  content::NavigateIframeToURL(contents, "iframe", frame_url);

  ASSERT_NE(nullptr,
            content::FrameMatchingPredicateOrNullptr(
                contents->GetPrimaryPage(),
                base::BindRepeating(content::FrameHasSourceUrl, frame_url)));
}

// `$removeparam` should not be activated if it comes from default filters
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, MAYBE_RemoveparamFromDefaultLists) {
  DisableAggressiveMode();

  UpdateAdBlockInstanceWithRules("*$subdocument,removeparam=evil");

  GURL tab_url =
      embedded_test_server()->GetURL("b.com", "/cosmetic_filtering.html");
#if !BUILDFLAG(IS_ANDROID)
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), tab_url));
#endif

  content::WebContents* contents = web_contents();

  GURL frame_url = embedded_test_server()->GetURL(
      "frame.com", "/cosmetic_frame.html?evil=true&test=true");
  content::NavigateIframeToURL(contents, "iframe", frame_url);

  content::RenderFrameHost* inner_frame = content::FrameMatchingPredicate(
      contents->GetPrimaryPage(),
      base::BindRepeating(content::FrameHasSourceUrl, frame_url));

  ASSERT_EQ("?evil=true&test=true",
            EvalJs(inner_frame, "window.location.search"));
}

// Verify that scripts violating a Content Security Policy from a `$csp` rule
// are not loaded.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, CspRule) {
  UpdateAdBlockInstanceWithRules(
      "||example.com^$csp=script-src 'nonce-abcdef' 'unsafe-eval' 'self'");

  const GURL url =
      embedded_test_server()->GetURL("example.com", "/csp_rules.html");
  NavigateToURL(url);
  content::WebContents* contents = web_contents();

  ASSERT_TRUE(ExecJs(contents, "window.allLoaded"));
  EXPECT_EQ(true, EvalJs(contents, "!!window.loadedNonceScript"));
  EXPECT_EQ(true, EvalJs(contents, "!!window.loadedEvalScript"));
  EXPECT_EQ(true, EvalJs(contents, "!!window.loadedSamePartyScript"));
  EXPECT_EQ(false, EvalJs(contents, "!!window.loadedThirdPartyScript"));
  EXPECT_EQ(false, EvalJs(contents, "!!window.loadedUnsafeInlineScript"));
  EXPECT_EQ(true, EvalJs(contents, "!!window.loadedDataImage"));

  // Violations of injected CSP directives do not increment the Shields counter
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 0ULL);
}

// Main-frame network navigations use the current destination's Shields key.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, CspRuleThirdPartyLogic) {
  // Applied to third-party only.
  UpdateAdBlockInstanceWithRules(
      "||example.com^$third-party,csp=script-src 'nonce-abcdef' "
      "'unsafe-eval' 'self'");

  {
    // Browser-initiated navigation (= no initiator). Document is first-party,
    // so the rule does not match.
    const GURL url =
        embedded_test_server()->GetURL("example.com", "/csp_rules.html");
    NavigateToURL(url);
    content::WebContents* contents = web_contents();

    ASSERT_TRUE(ExecJs(contents, "window.allLoaded"));
    EXPECT_EQ(true, EvalJs(contents, "!!window.loadedNonceScript"));
    EXPECT_EQ(true, EvalJs(contents, "!!window.loadedUnsafeInlineScript"));
  }

  {
    // Renderer navigation from about:blank. The main frame ignores the
    // initiator because `url::Origin::Create(request_url).opaque()` is false,
    // so the request URL is used and the rule does not match.
    NavigateToURL(GURL("about:blank"));
    const GURL url =
        embedded_test_server()->GetURL("example.com", "/csp_rules.html");
    ASSERT_TRUE(content::NavigateToURLFromRenderer(web_contents(), url));
    content::WebContents* contents = web_contents();

    ASSERT_TRUE(ExecJs(contents, "window.allLoaded"));
    EXPECT_EQ(true, EvalJs(contents, "!!window.loadedNonceScript"));
    EXPECT_EQ(true, EvalJs(contents, "!!window.loadedUnsafeInlineScript"));
  }

  {
    // Renderer-initiated cross-origin navigation from a regular site.
    // Such a navigation is always considered first-party and the rule does
    // not match.
    NavigateToURL(embedded_test_server()->GetURL("a.com", "/simple.html"));
    const GURL url =
        embedded_test_server()->GetURL("example.com", "/csp_rules.html");
    ASSERT_TRUE(content::NavigateToURLFromRenderer(web_contents(), url));
    content::WebContents* contents = web_contents();

    ASSERT_TRUE(ExecJs(contents, "window.allLoaded"));
    EXPECT_EQ(true, EvalJs(contents, "!!window.loadedNonceScript"));
    EXPECT_EQ(true, EvalJs(contents, "!!window.loadedUnsafeInlineScript"));
  }
}

// An about:blank popup opened from a.com records a.com as its Shields key.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, CspRuleAboutBlankPopup) {
  // Applied to third-party only.
  UpdateAdBlockInstanceWithRules(
      "||example.com^$third-party,csp=script-src 'nonce-abcdef' "
      "'unsafe-eval' 'self'");
  const GURL url =
      embedded_test_server()->GetURL("example.com", "/csp_rules.html");

  auto open_about_blank_popup = [&]() {
    NavigateToURL(embedded_test_server()->GetURL("a.com", "/simple.html"));
    content::WebContentsAddedObserver popup_observer;
    EXPECT_TRUE(ExecJs(web_contents(), "window.open('about:blank')"));
    content::WebContents* popup = popup_observer.GetWebContents();
    EXPECT_TRUE(content::WaitForLoadStop(popup));
    EXPECT_EQ("a.com",
              popup->GetPrimaryMainFrame()->GetLastCommittedOrigin().host());
    return popup;
  };

  {
    // Subframe of the popup. The first party is a.com, so the rule matches.
    content::WebContents* popup = open_about_blank_popup();
    ASSERT_TRUE(ExecJs(popup, content::JsReplace(R"(
      new Promise(resolve => {
        const frame = document.createElement('iframe');
        frame.onload = () => resolve(true);
        frame.src = $1;
        document.body.appendChild(frame);
      }))",
                                                 url)));
    content::RenderFrameHost* frame =
        content::ChildFrameAt(popup->GetPrimaryMainFrame(), 0);
    ASSERT_TRUE(frame);

    ASSERT_TRUE(ExecJs(frame, "window.allLoaded"));
    EXPECT_EQ(true, EvalJs(frame, "!!window.loadedNonceScript"));
    EXPECT_EQ(false, EvalJs(frame, "!!window.loadedUnsafeInlineScript"));
  }

  {
    // Popup navigated to example.com.
    // `url::Origin::Create(request_url).opaque()` is false, so the request URL
    // is used and the rule does not match.
    content::WebContents* popup = open_about_blank_popup();
    ASSERT_TRUE(content::NavigateToURLFromRenderer(popup, url));

    ASSERT_TRUE(ExecJs(popup, "window.allLoaded"));
    EXPECT_EQ(true, EvalJs(popup, "!!window.loadedNonceScript"));
    EXPECT_EQ(true, EvalJs(popup, "!!window.loadedUnsafeInlineScript"));
  }
}

// A sandboxed about:blank popup keeps the opening page's Shields key even
// though its DOM origin is derived from the opening subframe.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest,
                       CspRuleSandboxedIframeAboutBlankPopup) {
  // Applied to third-party only.
  UpdateAdBlockInstanceWithRules(
      "||a.com^$third-party,csp=script-src 'nonce-abcdef' 'unsafe-eval' "
      "'self'\n"
      "||b.com^$third-party,csp=script-src 'nonce-abcdef' 'unsafe-eval' "
      "'self'");

  NavigateToURL(embedded_test_server()->GetURL("a.com", "/simple.html"));
  ASSERT_NO_FATAL_FAILURE(AddSandboxedFrame(
      web_contents(), embedded_test_server()->GetURL("b.com", "/simple.html"),
      "allow-scripts allow-popups"));
  content::RenderFrameHost* sandboxed_frame =
      content::ChildFrameAt(web_contents(), 0);
  ASSERT_TRUE(sandboxed_frame);

  content::WebContents* popup = OpenPopup(sandboxed_frame, "about:blank");
  const url::Origin& popup_origin =
      popup->GetPrimaryMainFrame()->GetLastCommittedOrigin();
  ASSERT_TRUE(popup_origin.opaque());
  ASSERT_EQ("b.com", popup_origin.GetTupleOrPrecursorTupleIfOpaque().host());

  ASSERT_NO_FATAL_FAILURE(ExpectCspRuleBlockedFrame(
      embedded_test_server(), popup, "a.com", /*blocked=*/false));
  ASSERT_NO_FATAL_FAILURE(ExpectCspRuleBlockedFrame(
      embedded_test_server(), popup, "b.com", /*blocked=*/true));
}

// A c.com popup opened by a sandboxed b.com iframe in a.com stays sandboxed, so
// it has an opaque origin derived from c.com and its frames use c.com as first
// party, not the opener's top frame.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest,
                       CspRuleSandboxedIframeCrossSitePopup) {
  // Applied to third-party only.
  UpdateAdBlockInstanceWithRules(
      "||a.com^$third-party,csp=script-src 'nonce-abcdef' 'unsafe-eval' "
      "'self'\n"
      "||c.com^$third-party,csp=script-src 'nonce-abcdef' 'unsafe-eval' "
      "'self'");

  NavigateToURL(embedded_test_server()->GetURL("a.com", "/simple.html"));
  ASSERT_NO_FATAL_FAILURE(AddSandboxedFrame(
      web_contents(), embedded_test_server()->GetURL("b.com", "/simple.html"),
      "allow-scripts allow-popups"));
  content::RenderFrameHost* sandboxed_frame =
      content::ChildFrameAt(web_contents(), 0);
  ASSERT_TRUE(sandboxed_frame);

  content::WebContents* popup =
      OpenPopup(sandboxed_frame,
                embedded_test_server()->GetURL("c.com", "/simple.html").spec());
  const url::Origin& popup_origin =
      popup->GetPrimaryMainFrame()->GetLastCommittedOrigin();
  ASSERT_TRUE(popup_origin.opaque());
  ASSERT_EQ("c.com", popup_origin.GetTupleOrPrecursorTupleIfOpaque().host());

  ASSERT_NO_FATAL_FAILURE(ExpectCspRuleBlockedFrame(
      embedded_test_server(), popup, "a.com", /*blocked=*/true));
  ASSERT_NO_FATAL_FAILURE(ExpectCspRuleBlockedFrame(
      embedded_test_server(), popup, "c.com", /*blocked=*/false));
}

// An about:blank popup opened by b.com inside a.com uses a.com for matching,
// independently of its inherited b.com DOM origin.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, CspRuleIframeAboutBlankPopup) {
  // Applied to third-party only.
  UpdateAdBlockInstanceWithRules(
      "||a.com^$third-party,csp=script-src 'nonce-abcdef' 'unsafe-eval' "
      "'self'\n"
      "||b.com^$third-party,csp=script-src 'nonce-abcdef' 'unsafe-eval' "
      "'self'");

  NavigateToURL(embedded_test_server()->GetURL("a.com", "/simple.html"));
  ASSERT_NO_FATAL_FAILURE(AddFrame(
      web_contents(), embedded_test_server()->GetURL("b.com", "/simple.html")));
  content::RenderFrameHost* iframe = content::ChildFrameAt(web_contents(), 0);
  ASSERT_TRUE(iframe);

  content::WebContents* popup = OpenPopup(iframe, "about:blank");
  const url::Origin& popup_origin =
      popup->GetPrimaryMainFrame()->GetLastCommittedOrigin();
  ASSERT_FALSE(popup_origin.opaque());
  ASSERT_EQ("b.com", popup_origin.host());

  ASSERT_NO_FATAL_FAILURE(ExpectCspRuleBlockedFrame(
      embedded_test_server(), popup, "a.com", /*blocked=*/false));
  ASSERT_NO_FATAL_FAILURE(ExpectCspRuleBlockedFrame(
      embedded_test_server(), popup, "b.com", /*blocked=*/true));
}

// Measure the popup only after its opener changed. A live opener lookup, or
// an inherited loader factory consulting a replaced frame, would select c.com.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest,
                       CspRulePopupKeepsOriginAfterOpenerNavigation) {
  UpdateAdBlockInstanceWithRules(
      "*$third-party,csp=script-src 'nonce-abcdef' 'unsafe-eval' 'self'");
  NavigateToURL(embedded_test_server()->GetURL("a.com", "/simple.html"));
  auto* opener = web_contents();
  ASSERT_NO_FATAL_FAILURE(AddFrame(
      opener, embedded_test_server()->GetURL("b.com", "/simple.html")));
  auto* popup = OpenPopup(content::ChildFrameAt(opener, 0), "about:blank");

  ASSERT_TRUE(content::NavigateToURL(
      opener, embedded_test_server()->GetURL("c.com", "/simple.html")));
  ASSERT_NO_FATAL_FAILURE(ExpectCspRuleBlockedFrame(
      embedded_test_server(), popup, "a.com", /*blocked=*/false));
  ASSERT_NO_FATAL_FAILURE(ExpectCspRuleBlockedFrame(
      embedded_test_server(), popup, "b.com", /*blocked=*/true));
  ASSERT_NO_FATAL_FAILURE(ExpectCspRuleBlockedFrame(
      embedded_test_server(), popup, "c.com", /*blocked=*/true));
}

IN_PROC_BROWSER_TEST_F(AdBlockServiceTest,
                       CspRulePopupKeepsOriginAfterOpenerCloses) {
  UpdateAdBlockInstanceWithRules(
      "*$third-party,csp=script-src 'nonce-abcdef' 'unsafe-eval' 'self'");
  NavigateToURL(embedded_test_server()->GetURL("a.com", "/simple.html"));
  auto* opener = web_contents();
  ASSERT_NO_FATAL_FAILURE(AddFrame(
      opener, embedded_test_server()->GetURL("b.com", "/simple.html")));
  auto* popup = OpenPopup(content::ChildFrameAt(opener, 0), "about:blank");

  content::WebContentsDestroyedWatcher destroyed(opener);
  opener->ClosePage();
  destroyed.Wait();
  ASSERT_NO_FATAL_FAILURE(ExpectCspRuleBlockedFrame(
      embedded_test_server(), popup, "a.com", /*blocked=*/false));
  ASSERT_NO_FATAL_FAILURE(ExpectCspRuleBlockedFrame(
      embedded_test_server(), popup, "b.com", /*blocked=*/true));
}

IN_PROC_BROWSER_TEST_F(AdBlockServiceTest,
                       CspRulePopupKeepsOriginAfterOpeningFrameRemoved) {
  UpdateAdBlockInstanceWithRules(
      "*$third-party,csp=script-src 'nonce-abcdef' 'unsafe-eval' 'self'");
  NavigateToURL(embedded_test_server()->GetURL("a.com", "/simple.html"));
  auto* opener = web_contents();
  ASSERT_NO_FATAL_FAILURE(AddFrame(
      opener, embedded_test_server()->GetURL("b.com", "/simple.html")));
  auto* frame = content::ChildFrameAt(opener, 0);
  auto* popup = OpenPopup(frame, "about:blank");

  content::RenderFrameDeletedObserver deleted(frame);
  ASSERT_TRUE(ExecJs(opener, "document.querySelector('iframe').remove()"));
  deleted.WaitUntilDeleted();
  ASSERT_NO_FATAL_FAILURE(ExpectCspRuleBlockedFrame(
      embedded_test_server(), popup, "a.com", /*blocked=*/false));
  ASSERT_NO_FATAL_FAILURE(ExpectCspRuleBlockedFrame(
      embedded_test_server(), popup, "b.com", /*blocked=*/true));
}

IN_PROC_BROWSER_TEST_F(AdBlockServiceTest,
                       CspRulePopupKeepsDefaultsAfterOpenerNavigation) {
  UpdateAdBlockInstanceWithRules(
      "*$third-party,csp=script-src 'nonce-abcdef' 'unsafe-eval' 'self'");
  NavigateToURL(GURL("data:text/html,<body></body>"));
  auto* opener = web_contents();
  ASSERT_NO_FATAL_FAILURE(AddFrame(
      opener, embedded_test_server()->GetURL("b.com", "/simple.html")));
  auto* popup = OpenPopup(content::ChildFrameAt(opener, 0), "about:blank");

  ASSERT_TRUE(content::NavigateToURL(
      opener, embedded_test_server()->GetURL("c.com", "/simple.html")));
  ASSERT_NO_FATAL_FAILURE(ExpectCspRuleBlockedFrame(
      embedded_test_server(), popup, "b.com", /*blocked=*/true));
  ASSERT_NO_FATAL_FAILURE(ExpectCspRuleBlockedFrame(
      embedded_test_server(), popup, "c.com", /*blocked=*/true));
}

IN_PROC_BROWSER_TEST_F(AdBlockServiceTest,
                       CspRulePopupRestoresOriginAfterOpenerCloses) {
  UpdateAdBlockInstanceWithRules(
      "*$third-party,csp=script-src 'nonce-abcdef' 'unsafe-eval' 'self'");
  NavigateToURL(embedded_test_server()->GetURL("a.com", "/simple.html"));
  auto* opener = web_contents();
  ASSERT_NO_FATAL_FAILURE(AddFrame(
      opener, embedded_test_server()->GetURL("b.com", "/simple.html")));
  auto* popup = OpenPopup(content::ChildFrameAt(opener, 0), "about:blank");
  ASSERT_TRUE(
      content::NavigateToURLFromRenderer(popup, GURL("about:blank?history")));
  const auto document = popup->GetPrimaryMainFrame()->GetWeakDocumentPtr();
  ASSERT_TRUE(content::NavigateToURL(
      popup, embedded_test_server()->GetURL("c.com", "/simple.html")));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !document.AsRenderFrameHostIfValid(); }));
  content::WebContentsDestroyedWatcher destroyed(opener);
  opener->ClosePage();
  destroyed.Wait();

  ASSERT_TRUE(content::HistoryGoBack(popup));
  ASSERT_EQ(GURL("about:blank?history"), popup->GetLastCommittedURL());
  ASSERT_NO_FATAL_FAILURE(ExpectCspRuleBlockedFrame(
      embedded_test_server(), popup, "a.com", /*blocked=*/false));
  ASSERT_NO_FATAL_FAILURE(ExpectCspRuleBlockedFrame(
      embedded_test_server(), popup, "b.com", /*blocked=*/true));
}

// Sandboxing does not change the outermost document's recorded Shields key.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, CspRuleSandboxedInitiator) {
  // Applied to third-party only.
  UpdateAdBlockInstanceWithRules(
      "||example.com^$third-party,csp=script-src 'nonce-abcdef' "
      "'unsafe-eval' 'self'");

  const GURL url =
      embedded_test_server()->GetURL("example.com", "/csp_rules.html");

  {
    // example.com document served with `Content-Security-Policy: sandbox`.
    // Its subframe on example.com is first-party, so the rule does not match.
    NavigateToURL(embedded_test_server()->GetURL(
        "example.com", "/csp_sandboxed_main_frame.html"));
    content::RenderFrameHost* main_frame =
        web_contents()->GetPrimaryMainFrame();
    ASSERT_TRUE(main_frame->GetLastCommittedOrigin().opaque());

    ASSERT_NO_FATAL_FAILURE(AddFrame(main_frame, url));
    content::RenderFrameHost* frame = content::ChildFrameAt(main_frame, 0);
    ASSERT_TRUE(frame);
    ASSERT_TRUE(ExecJs(frame, "window.allLoaded"));
    EXPECT_EQ(true, EvalJs(frame, "!!window.loadedNonceScript"));
    EXPECT_EQ(true, EvalJs(frame, "!!window.loadedUnsafeInlineScript"));
  }

  {
    // a.com document served with `Content-Security-Policy: sandbox`. Its
    // subframe on example.com is third-party, so the rule matches.
    NavigateToURL(embedded_test_server()->GetURL(
        "a.com", "/csp_sandboxed_main_frame.html"));
    content::RenderFrameHost* main_frame =
        web_contents()->GetPrimaryMainFrame();
    ASSERT_TRUE(main_frame->GetLastCommittedOrigin().opaque());

    ASSERT_NO_FATAL_FAILURE(AddFrame(main_frame, url));
    content::RenderFrameHost* frame = content::ChildFrameAt(main_frame, 0);
    ASSERT_TRUE(frame);
    ASSERT_TRUE(ExecJs(frame, "window.allLoaded"));
    EXPECT_EQ(true, EvalJs(frame, "!!window.loadedNonceScript"));
    EXPECT_EQ(false, EvalJs(frame, "!!window.loadedUnsafeInlineScript"));
  }

  {
    // Sandboxed about:blank iframe on example.com. It inherits an opaque
    // origin derived from example.com, so its example.com subframe is
    // first-party and the rule does not match.
    NavigateToURL(
        embedded_test_server()->GetURL("example.com", "/simple.html"));
    ASSERT_NO_FATAL_FAILURE(AddSandboxedFrame(
        web_contents(), GURL("about:blank"), "allow-scripts"));
    content::RenderFrameHost* sandboxed_frame =
        content::ChildFrameAt(web_contents(), 0);
    ASSERT_TRUE(sandboxed_frame);
    ASSERT_TRUE(sandboxed_frame->GetLastCommittedOrigin().opaque());

    ASSERT_NO_FATAL_FAILURE(AddFrame(sandboxed_frame, url));
    content::RenderFrameHost* frame = content::ChildFrameAt(sandboxed_frame, 0);
    ASSERT_TRUE(frame);
    ASSERT_TRUE(ExecJs(frame, "window.allLoaded"));
    EXPECT_EQ(true, EvalJs(frame, "!!window.loadedNonceScript"));
    EXPECT_EQ(true, EvalJs(frame, "!!window.loadedUnsafeInlineScript"));
  }

  {
    // Sandboxed about:blank iframe on a.com. Its example.com subframe is
    // third-party, so the rule matches.
    NavigateToURL(embedded_test_server()->GetURL("a.com", "/simple.html"));
    ASSERT_NO_FATAL_FAILURE(AddSandboxedFrame(
        web_contents(), GURL("about:blank"), "allow-scripts"));
    content::RenderFrameHost* sandboxed_frame =
        content::ChildFrameAt(web_contents(), 0);
    ASSERT_TRUE(sandboxed_frame);
    ASSERT_TRUE(sandboxed_frame->GetLastCommittedOrigin().opaque());

    ASSERT_NO_FATAL_FAILURE(AddFrame(sandboxed_frame, url));
    content::RenderFrameHost* frame = content::ChildFrameAt(sandboxed_frame, 0);
    ASSERT_TRUE(frame);
    ASSERT_TRUE(ExecJs(frame, "window.allLoaded"));
    EXPECT_EQ(true, EvalJs(frame, "!!window.loadedNonceScript"));
    EXPECT_EQ(false, EvalJs(frame, "!!window.loadedUnsafeInlineScript"));
  }

  {
    // Sandboxed iframe loading a document from example.com, embedded in
    // example.com. Its own subframe on example.com is first-party.
    NavigateToURL(
        embedded_test_server()->GetURL("example.com", "/simple.html"));
    ASSERT_NO_FATAL_FAILURE(AddSandboxedFrame(
        web_contents(),
        embedded_test_server()->GetURL("example.com", "/simple.html"),
        "allow-scripts"));
    content::RenderFrameHost* sandboxed_frame =
        content::ChildFrameAt(web_contents(), 0);
    ASSERT_TRUE(sandboxed_frame);
    ASSERT_TRUE(sandboxed_frame->GetLastCommittedOrigin().opaque());

    ASSERT_NO_FATAL_FAILURE(AddFrame(sandboxed_frame, url));
    content::RenderFrameHost* frame = content::ChildFrameAt(sandboxed_frame, 0);
    ASSERT_TRUE(frame);
    ASSERT_TRUE(ExecJs(frame, "window.allLoaded"));
    EXPECT_EQ(true, EvalJs(frame, "!!window.loadedNonceScript"));
    EXPECT_EQ(true, EvalJs(frame, "!!window.loadedUnsafeInlineScript"));
  }
}

// Subframes use the top frame origin as first party, not the frame that
// loaded them.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, CspRuleNestedFrameUsesTopFrame) {
  // Applied to third-party only.
  UpdateAdBlockInstanceWithRules(
      "||example.com^$third-party,csp=script-src 'nonce-abcdef' "
      "'unsafe-eval' 'self'");

  const GURL url =
      embedded_test_server()->GetURL("example.com", "/csp_rules.html");

  {
    // example.com frame nested in an example.com frame on a.com. The nested
    // frame is third-party to a.com, so the rule matches.
    NavigateToURL(embedded_test_server()->GetURL("a.com", "/simple.html"));
    ASSERT_NO_FATAL_FAILURE(AddFrame(web_contents(), url));
    content::RenderFrameHost* outer_frame =
        content::ChildFrameAt(web_contents(), 0);
    ASSERT_TRUE(outer_frame);
    ASSERT_NO_FATAL_FAILURE(AddFrame(outer_frame, url));
    content::RenderFrameHost* frame = content::ChildFrameAt(outer_frame, 0);
    ASSERT_TRUE(frame);
    ASSERT_TRUE(ExecJs(frame, "window.allLoaded"));
    EXPECT_EQ(true, EvalJs(frame, "!!window.loadedNonceScript"));
    EXPECT_EQ(false, EvalJs(frame, "!!window.loadedUnsafeInlineScript"));
  }

  {
    // example.com frame nested in an a.com frame on example.com. The nested
    // frame is first-party to example.com, so the rule does not match.
    NavigateToURL(
        embedded_test_server()->GetURL("example.com", "/simple.html"));
    ASSERT_NO_FATAL_FAILURE(
        AddFrame(web_contents(),
                 embedded_test_server()->GetURL("a.com", "/simple.html")));
    content::RenderFrameHost* outer_frame =
        content::ChildFrameAt(web_contents(), 0);
    ASSERT_TRUE(outer_frame);
    ASSERT_NO_FATAL_FAILURE(AddFrame(outer_frame, url));
    content::RenderFrameHost* frame = content::ChildFrameAt(outer_frame, 0);
    ASSERT_TRUE(frame);
    ASSERT_TRUE(ExecJs(frame, "window.allLoaded"));
    EXPECT_EQ(true, EvalJs(frame, "!!window.loadedNonceScript"));
    EXPECT_EQ(true, EvalJs(frame, "!!window.loadedUnsafeInlineScript"));
  }
}

// A browser-initiated data: page has an opaque origin without a precursor, so
// its frames use an opaque first party and not the frame that loaded them.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, CspRuleOpaqueTopFrame) {
  // Applied to third-party only.
  UpdateAdBlockInstanceWithRules(
      "||example.com^$third-party,csp=script-src 'nonce-abcdef' "
      "'unsafe-eval' 'self'");

  const GURL url =
      embedded_test_server()->GetURL("example.com", "/csp_rules.html");

  NavigateToURL(GURL("data:text/html,<body></body>"));
  content::RenderFrameHost* main_frame = web_contents()->GetPrimaryMainFrame();
  ASSERT_TRUE(main_frame->GetLastCommittedOrigin().opaque());
  ASSERT_FALSE(main_frame->GetLastCommittedOrigin()
                   .GetTupleOrPrecursorTupleIfOpaque()
                   .IsValid());

  // example.com frame nested in an example.com frame. The nested frame is
  // third-party to the opaque top frame, so the rule matches.
  ASSERT_NO_FATAL_FAILURE(AddFrame(main_frame, url));
  content::RenderFrameHost* outer_frame = content::ChildFrameAt(main_frame, 0);
  ASSERT_TRUE(outer_frame);
  ASSERT_NO_FATAL_FAILURE(AddFrame(outer_frame, url));
  content::RenderFrameHost* frame = content::ChildFrameAt(outer_frame, 0);
  ASSERT_TRUE(frame);
  ASSERT_TRUE(ExecJs(frame, "window.allLoaded"));
  EXPECT_EQ(true, EvalJs(frame, "!!window.loadedNonceScript"));
  EXPECT_EQ(false, EvalJs(frame, "!!window.loadedUnsafeInlineScript"));
}

// A main frame redirected from b.com to c.com uses c.com as first party, not
// the a.com page that started the navigation or the b.com redirect source.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, CspRuleMainFrameRedirect) {
  // The first-party rule blocks inline scripts. The third-party rule omits
  // 'self', so it would also block the same-party script.
  UpdateAdBlockInstanceWithRules(
      "||c.com^$~third-party,csp=script-src 'nonce-abcdef' 'unsafe-eval' "
      "'self'\n"
      "||c.com^$third-party,csp=script-src 'nonce-abcdef' 'unsafe-eval'");

  NavigateToURL(embedded_test_server()->GetURL("a.com", "/simple.html"));
  const GURL final_url =
      embedded_test_server()->GetURL("c.com", "/csp_rules.html");
  ASSERT_TRUE(content::NavigateToURLFromRenderer(
      web_contents(),
      embedded_test_server()->GetURL("b.com",
                                     "/cross-site/c.com/csp_rules.html"),
      final_url));

  content::WebContents* contents = web_contents();
  ASSERT_TRUE(ExecJs(contents, "window.allLoaded"));
  EXPECT_EQ(true, EvalJs(contents, "!!window.loadedNonceScript"));
  EXPECT_EQ(true, EvalJs(contents, "!!window.loadedSamePartyScript"));
  EXPECT_EQ(false, EvalJs(contents, "!!window.loadedUnsafeInlineScript"));
}

// A frame redirected from b.com uses the a.com top frame as first party, not
// the redirect source or the final URL.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, CspRuleFrameRedirect) {
  // Applied to third-party only.
  UpdateAdBlockInstanceWithRules(
      "||a.com^$third-party,csp=script-src 'nonce-abcdef' 'unsafe-eval' "
      "'self'\n"
      "||c.com^$third-party,csp=script-src 'nonce-abcdef' 'unsafe-eval' "
      "'self'");

  NavigateToURL(embedded_test_server()->GetURL("a.com", "/simple.html"));
  ASSERT_NO_FATAL_FAILURE(ExpectCspRuleBlockedFrameAt(
      web_contents(),
      embedded_test_server()->GetURL("b.com",
                                     "/cross-site/c.com/csp_rules.html"),
      "c.com", /*blocked=*/true));
  ASSERT_NO_FATAL_FAILURE(ExpectCspRuleBlockedFrameAt(
      web_contents(),
      embedded_test_server()->GetURL("b.com",
                                     "/cross-site/a.com/csp_rules.html"),
      "a.com", /*blocked=*/false));
}

// A popup from a.com that redirects from b.com to a sandboxed c.com document
// has an opaque origin derived from c.com, so its frames use c.com as first
// party, not the opener or the redirect source.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, CspRuleSandboxedPopupRedirect) {
  // Applied to third-party only.
  UpdateAdBlockInstanceWithRules(
      "||a.com^$third-party,csp=script-src 'nonce-abcdef' 'unsafe-eval' "
      "'self'\n"
      "||b.com^$third-party,csp=script-src 'nonce-abcdef' 'unsafe-eval' "
      "'self'\n"
      "||c.com^$third-party,csp=script-src 'nonce-abcdef' 'unsafe-eval' "
      "'self'");

  NavigateToURL(embedded_test_server()->GetURL("a.com", "/simple.html"));
  content::WebContents* popup = OpenPopup(
      web_contents(),
      embedded_test_server()
          ->GetURL("b.com", "/cross-site/c.com/csp_sandboxed_main_frame.html")
          .spec());
  ASSERT_EQ(
      embedded_test_server()->GetURL("c.com", "/csp_sandboxed_main_frame.html"),
      popup->GetPrimaryMainFrame()->GetLastCommittedURL());
  const url::Origin& popup_origin =
      popup->GetPrimaryMainFrame()->GetLastCommittedOrigin();
  ASSERT_TRUE(popup_origin.opaque());
  ASSERT_EQ("c.com", popup_origin.GetTupleOrPrecursorTupleIfOpaque().host());

  ASSERT_NO_FATAL_FAILURE(ExpectCspRuleBlockedFrame(
      embedded_test_server(), popup, "a.com", /*blocked=*/true));
  ASSERT_NO_FATAL_FAILURE(ExpectCspRuleBlockedFrame(
      embedded_test_server(), popup, "b.com", /*blocked=*/true));
  ASSERT_NO_FATAL_FAILURE(ExpectCspRuleBlockedFrame(
      embedded_test_server(), popup, "c.com", /*blocked=*/false));
}

// Verify that Content Security Policies from multiple `$csp` rules are
// combined.
//
// The policy resulting from two of the same kind of directive will be the
// union of both.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, CspRuleMerging) {
  UpdateAdBlockInstanceWithRules(
      "||example.com^$csp=script-src 'nonce-abcdef' 'unsafe-eval' 'self'");
  UpdateCustomAdBlockInstanceWithRules(
      "||example.com^$csp=img-src 'none'\n"
      "||sub.example.com^$csp=script-src 'nonce-abcdef' "
      "'unsafe-eval' 'unsafe-inline'");

  const GURL url =
      embedded_test_server()->GetURL("sub.example.com", "/csp_rules.html");
  NavigateToURL(url);
  content::WebContents* contents = web_contents();

  ASSERT_TRUE(ExecJs(contents, "window.allLoaded"));
  EXPECT_EQ(true, EvalJs(contents, "!!window.loadedNonceScript"));
  EXPECT_EQ(true, EvalJs(contents, "!!window.loadedEvalScript"));
  EXPECT_EQ(false, EvalJs(contents, "!!window.loadedSamePartyScript"));
  EXPECT_EQ(false, EvalJs(contents, "!!window.loadedThirdPartyScript"));
  EXPECT_EQ(false, EvalJs(contents, "!!window.loadedUnsafeInlineScript"));
  EXPECT_EQ(false, EvalJs(contents, "!!window.loadedDataImage"));

  // Violations of injected CSP directives do not increment the Shields counter
  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 0ULL);
}

// Lists with `hidden` set to `true` should not be shown in `GetRegionalLists`.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, HiddenListsNotPresented) {
  std::vector<brave_shields::FilterListCatalogEntry> filter_list_catalog;
  filter_list_catalog.push_back(brave_shields::FilterListCatalogEntry(
      "uuid1", "https://example.com", "Hidden list", {},
      "https://support.example.com", "first list", true, false, false, 0, {},
      crypto::SHA256Hash(base::as_byte_span(std::string_view("pubkey1")))));
  filter_list_catalog.push_back(brave_shields::FilterListCatalogEntry(
      "uuid2", "https://example.com", "Normal list", {},
      "https://support.example.com", "second list", false, false, false, 0, {},
      crypto::SHA256Hash(base::as_byte_span(std::string_view("pubkey2")))));
  component_service_manager()->SetFilterListCatalog(filter_list_catalog);

  auto regional_lists = component_service_manager()->GetRegionalLists();

  ASSERT_EQ(regional_lists.size(), 1UL);
}

// Verify that scripts violating a Content Security Policy from a `$csp` rule
// are not loaded.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, CspRuleShieldsDown) {
  UpdateAdBlockInstanceWithRules(
      "||example.com^$csp=script-src 'nonce-abcdef' 'unsafe-eval' 'self'");

  const GURL url =
      embedded_test_server()->GetURL("example.com", "/csp_rules.html");
  ShieldsDown(url);

  NavigateToURL(url);
  content::WebContents* contents = web_contents();

  ASSERT_TRUE(ExecJs(contents, "window.allLoaded"));
  EXPECT_EQ(true, EvalJs(contents, "!!window.loadedNonceScript"));
  EXPECT_EQ(true, EvalJs(contents, "!!window.loadedEvalScript"));
  EXPECT_EQ(true, EvalJs(contents, "!!window.loadedSamePartyScript"));
  EXPECT_EQ(true, EvalJs(contents, "!!window.loadedThirdPartyScript"));
  EXPECT_EQ(true, EvalJs(contents, "!!window.loadedUnsafeInlineScript"));
  EXPECT_EQ(true, EvalJs(contents, "!!window.loadedDataImage"));

  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 0ULL);
}

class CosmeticFilteringFlagDisabledTest : public AdBlockServiceTest {
 public:
  CosmeticFilteringFlagDisabledTest() {
    feature_list_.InitAndDisableFeature(kBraveAdblockCosmeticFiltering);
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

// Ensure no cosmetic filtering occurs when the feature flag is disabled
IN_PROC_BROWSER_TEST_F(CosmeticFilteringFlagDisabledTest,
                       CosmeticFilteringSimple) {
  UpdateAdBlockInstanceWithRules(
      "b.com###ad-banner\n"
      "##.ad");

  GURL tab_url =
      embedded_test_server()->GetURL("b.com", "/cosmetic_filtering.html");
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  ASSERT_EQ(true, EvalJs(contents,
                         "checkSelector('#ad-banner', 'display', 'block')"));

  ASSERT_EQ(true, EvalJs(contents,
                         "checkSelector('.ad-banner', 'display', 'block')"));

  ASSERT_EQ(true, EvalJs(contents, "checkSelector('.ad', 'display', 'block')"));
}

class ProceduralFilteringFlagDisabledTest : public AdBlockServiceTest {
 public:
  ProceduralFilteringFlagDisabledTest() {
    feature_list_.InitAndDisableFeature(kBraveAdblockProceduralFiltering);
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

// Ensure no cosmetic filtering occurs when the feature flag is disabled
IN_PROC_BROWSER_TEST_F(ProceduralFilteringFlagDisabledTest,
                       ProceduralFilteringDisabledHasText) {
  UpdateAdBlockInstanceWithRules(
      "a.com##.string-cases > div:has-text(hide me)\n"
      "a.com##.regex-cases > div:has-text(/should be [a-z]{6}\\./)\n"
      "a.com##.items:has-text(Sponsored)\n"
      "a.com##.items2:has-text(Sponsored) + .container:has-text(Ad)");

  GURL tab_url =
      embedded_test_server()->GetURL("a.com", "/cosmetic_filtering.html");
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  {
    auto result = EvalJs(
        contents,
        R"(waitCSSSelector('#procedural-filter-has-text [data-expect]', 'display', 'block'))");
    ASSERT_TRUE(result.is_ok());
    EXPECT_EQ(base::Value(true), result);
  }
}

#if BUILDFLAG(ENABLE_PLAYLIST)
class CosmeticFilteringPlaylistFlagEnabledTest : public AdBlockServiceTest {
 public:
  CosmeticFilteringPlaylistFlagEnabledTest() {
    feature_list_.InitAndEnableFeature(playlist::features::kPlaylist);
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

// Check cosmetic filtering is applied to any loading from Playlist's
// background web contents.
IN_PROC_BROWSER_TEST_F(CosmeticFilteringPlaylistFlagEnabledTest,
                       AllowCosmeticFiltering) {
  const GURL url =
      embedded_test_server()->GetURL("b.com", "/cosmetic_filtering.html");

  // Set cosmetic filtering is not enabled.
  brave_shields::SetCosmeticFilteringControlType(
      content_settings(), brave_shields::ControlType::ALLOW, url);
  UpdateAdBlockInstanceWithRules("b.com###ad-banner");

  playlist::PlaylistBackgroundWebContentses background_web_contentses(
      profile(),
      playlist::PlaylistServiceFactory::GetForBrowserContext(profile()));
  background_web_contentses.Add(url, base::DoNothing());

  auto* web_contents = &background_web_contentses.web_contents();
  EXPECT_TRUE(content::WaitForLoadStop(web_contents));

  // Check filter is applied properly.
  EXPECT_EQ(false, EvalJs(web_contents,
                          "checkSelector('#ad-banner', 'display', 'block')"));
}
#endif  // BUILDFLAG(ENABLE_PLAYLIST)

#if BUILDFLAG(ENABLE_AI_CHAT)
// Verify that cosmetic filtering is applied to the background WebContents
// created by AssociatedURLContent (used when attaching history/bookmark URLs to
// Leo). Previously, PageSpecificContentSettings was not attached to these
// background WebContents, so RendererContentSettingRules were never delivered
// to the renderer, causing IsCosmeticFilteringEnabled() to return false.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest,
                       CosmeticFilteringAppliedToAssociatedURLContent) {
  UpdateAdBlockInstanceWithRules("b.com###ad-banner");

  GURL url =
      embedded_test_server()->GetURL("b.com", "/cosmetic_filtering.html");

  auto associated_content = std::make_unique<ai_chat::AssociatedURLContent>(
      url, u"Test Page", profile(),
      base::BindOnce(&brave::AttachPrivacySensitiveTabHelpers));

  // Trigger the navigation by requesting content.
  associated_content->GetContent(base::DoNothing());

  content::WebContents* bg_web_contents =
      associated_content->GetWebContentsForTesting();
  ASSERT_TRUE(bg_web_contents);
  EXPECT_TRUE(content::WaitForLoadStop(bg_web_contents));

  // The #ad-banner element should be hidden by the cosmetic filter rule.
  EXPECT_EQ(false, EvalJs(bg_web_contents,
                          "checkSelector('#ad-banner', 'display', 'block')"));
}
#endif  // BUILDFLAG(ENABLE_AI_CHAT)

// Ensure no cosmetic filtering occurs when the shields setting is disabled
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, CosmeticFilteringDisabled) {
  brave_shields::SetCosmeticFilteringControlType(
      content_settings(), brave_shields::ControlType::ALLOW, GURL());
  UpdateAdBlockInstanceWithRules(
      "b.com###ad-banner\n"
      "##.ad");

  GURL tab_url =
      embedded_test_server()->GetURL("b.com", "/cosmetic_filtering.html");
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  ASSERT_EQ(true, EvalJs(contents,
                         "checkSelector('#ad-banner', 'display', 'block')"));

  ASSERT_EQ(true, EvalJs(contents,
                         "checkSelector('.ad-banner', 'display', 'block')"));

  ASSERT_EQ(true, EvalJs(contents, "checkSelector('.ad', 'display', 'block')"));
}

// Test simple cosmetic filtering
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, CosmeticFilteringSimple) {
  UpdateAdBlockInstanceWithRules(
      "b.com###ad-banner\n"
      "##.ad");

  GURL tab_url =
      embedded_test_server()->GetURL("b.com", "/cosmetic_filtering.html");
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  auto result_first =
      EvalJs(contents, R"(waitCSSSelector('#ad-banner', 'display', 'none'))");
  ASSERT_TRUE(result_first.is_ok());
  EXPECT_EQ(base::Value(true), result_first);

  auto result_second =
      EvalJs(contents, R"(waitCSSSelector('.ad-banner', 'display', 'block'))");
  ASSERT_TRUE(result_second.is_ok());
  EXPECT_EQ(base::Value(true), result_second);

  auto result_third =
      EvalJs(contents, R"(waitCSSSelector('.ad', 'display', 'none'))");
  ASSERT_TRUE(result_third.is_ok());
  EXPECT_EQ(base::Value(true), result_third);
}

// Test that cosmetic filtering is applied independently in a third-party child
// frame
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, CosmeticFilteringFrames) {
  UpdateAdBlockInstanceWithRules("frame.com##.ad\n");

  GURL tab_url =
      embedded_test_server()->GetURL("b.com", "/cosmetic_filtering.html");
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  GURL frame_url =
      embedded_test_server()->GetURL("frame.com", "/cosmetic_frame.html");
  content::NavigateIframeToURL(contents, "iframe", frame_url);

  content::RenderFrameHost* inner_frame = content::FrameMatchingPredicate(
      contents->GetPrimaryPage(),
      base::BindRepeating(content::FrameHasSourceUrl, frame_url));

  auto frame_result = EvalJs(inner_frame, R"(
          const testdiv = document.getElementById('testdiv');
          console.error(testdiv);
          const style = window.getComputedStyle(testdiv);
          style['display'] === 'none'
        )");
  ASSERT_TRUE(frame_result.is_ok());
  EXPECT_EQ(base::Value(true), frame_result);

  auto main_result =
      EvalJs(contents, R"(checkSelector('.ad', 'display', 'block'))");
  ASSERT_TRUE(main_result.is_ok());
  EXPECT_EQ(base::Value(true), main_result);
}

// Test cosmetic filtering ignores rules with the `:has` pseudoclass in standard
// blocking mode
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest,
                       CosmeticFilteringHasPseudoclassStandard) {
  DisableAggressiveMode();
  UpdateAdBlockInstanceWithRules("b.com##.container:has(#promotion)\n");

  GURL tab_url =
      embedded_test_server()->GetURL("b.com", "/cosmetic_filtering.html");
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  EXPECT_EQ(true, EvalJs(contents,
                         "checkSelector('.container', 'display', 'block')"));
}

// Test cosmetic filtering applies rules with the `:has` pseudoclass in
// aggressive blocking mode
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest,
                       CosmeticFilteringHasPseudoclassAggressive) {
  UpdateAdBlockInstanceWithRules("b.com##.container:has(#promotion)\n");

  GURL tab_url =
      embedded_test_server()->GetURL("b.com", "/cosmetic_filtering.html");
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  // the `#promotion` element's container is hidden
  EXPECT_EQ("none", EvalJs(contents,
                           "window.getComputedStyle(document.getElementById('"
                           "promotion').parentElement).display"));

  // the `#real-user-content` element's container is not hidden
  EXPECT_EQ("block", EvalJs(contents,
                            "window.getComputedStyle(document.getElementById('"
                            "real-user-content').parentElement).display"));

  // both inner elements have no new styles applied
  EXPECT_EQ(true, EvalJs(contents,
                         "checkSelector('#promotion', 'display', 'block')"));
  EXPECT_EQ(true,
            EvalJs(contents,
                   "checkSelector('#real-user-content', 'display', 'block')"));
}

// Test cosmetic filtering ignores content determined to be 1st party
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, CosmeticFilteringProtect1p) {
  DisableAggressiveMode();
  UpdateAdBlockInstanceWithRules(
      "appspot.com##.fpsponsored\n"
      "appspot.com##.fpsponsored1\n"
      "appspot.com##.fpsponsored2\n"
      "appspot.com##.fpsponsored3\n"
      "appspot.com##.fpsponsored4\n"
      "appspot.com##.fpsponsored5\n");

  // *.appspot.com is used here to check the eTLD logic.
  // It's a private suffix from https://publicsuffix.org/list/
  GURL tab_url = embedded_test_server()->GetURL("test.lion.appspot.com",
                                                "/cosmetic_filtering.html");
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  EXPECT_EQ(true,
            EvalJs(contents,
                   "checkSelector('#relative-url-div', 'display', 'block')"));
  EXPECT_EQ(true,
            EvalJs(contents,
                   "checkSelector('#same-origin-div', 'display', 'block')"));
  EXPECT_EQ(
      true,
      EvalJs(contents, "checkSelector('#subdomain-div', 'display', 'block')"));
  EXPECT_EQ(true, EvalJs(contents,
                         "checkSelector('#same-etld', 'display', 'block')"));
  EXPECT_EQ(true, EvalJs(contents,
                         "checkSelector('#another-etld', 'display', 'none')"));
  EXPECT_EQ(true, EvalJs(contents,
                         "checkSelector('#another-etld-significant-text', "
                         "'display', 'block')"));
}

// Test cosmetic filtering bypasses 1st party checks in Aggressive mode
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, CosmeticFilteringHide1pContent) {
  UpdateAdBlockInstanceWithRules("b.com##.fpsponsored\n");

  GURL tab_url =
      embedded_test_server()->GetURL("b.com", "/cosmetic_filtering.html");
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  auto result =
      EvalJs(contents, R"(waitCSSSelector('.fpsponsored', 'display', 'none'))");
  ASSERT_TRUE(result.is_ok());
  EXPECT_EQ(base::Value(true), result);
}

// Test cosmetic filtering on elements added dynamically
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, CosmeticFilteringDynamic) {
  UpdateAdBlockInstanceWithRules("##.blockme\n##.hide-innerhtml");

  GURL tab_url =
      embedded_test_server()->GetURL("b.com", "/cosmetic_filtering.html");
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  auto result_first = EvalJs(contents,
                             R"(addElementsDynamically();
        waitCSSSelector('.blockme', 'display', 'none'))");
  ASSERT_TRUE(result_first.is_ok());
  EXPECT_EQ(base::Value(true), result_first);

  auto result_second = EvalJs(
      contents, R"(waitCSSSelector('.dontblockme', 'display', 'block'))");
  ASSERT_TRUE(result_second.is_ok());
  EXPECT_EQ(base::Value(true), result_second);

  // this class is added by setting an element's innerHTML, which doesn't
  // trigger a MutationObserver update
  auto result_third = EvalJs(
      contents, R"(waitCSSSelector('.hide-innerhtml', 'display', 'none'))");
  ASSERT_TRUE(result_third.is_ok());
  EXPECT_EQ(base::Value(true), result_third);
}

// Test cosmetic filtering on elements added dynamically, using a rule from the
// custom filters
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, CosmeticFilteringDynamicCustom) {
  ASSERT_TRUE(g_brave_browser_process->ad_block_service()
                  ->custom_filters_provider()
                  ->UpdateCustomFilters("##.blockme"));

  GURL tab_url =
      embedded_test_server()->GetURL("b.com", "/cosmetic_filtering.html");
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  auto result_first = EvalJs(contents,
                             R"(addElementsDynamically();
        waitCSSSelector('.blockme', 'display', 'none'))");
  ASSERT_TRUE(result_first.is_ok());
  EXPECT_EQ(base::Value(true), result_first);

  auto result_second = EvalJs(
      contents, R"(waitCSSSelector('.dontblockme', 'display', 'block'))");
  ASSERT_TRUE(result_second.is_ok());
  EXPECT_EQ(base::Value(true), result_second);
}

// Test cosmetic filtering ignores generic cosmetic rules in the presence of a
// `generichide` exception rule, both for elements added dynamically and
// elements present at page load
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, CosmeticFilteringGenerichide) {
  UpdateAdBlockInstanceWithRules(
      "##.blockme\n"
      "##img[src=\"https://example.com/logo.png\"]\n"
      "@@||b.com$generichide");

  GURL tab_url =
      embedded_test_server()->GetURL("b.com", "/cosmetic_filtering.html");
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  ASSERT_EQ(true, EvalJs(contents,
                         "addElementsDynamically();\n"
                         "checkSelector('.blockme', 'display', 'inline')"));

  ASSERT_EQ(true,
            EvalJs(contents,
                   "checkSelector('img[src=\"https://example.com/logo.png\"]', "
                   "'display', 'inline')"));
}

// Test custom style rules
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, CosmeticFilteringCustomStyle) {
  UpdateAdBlockInstanceWithRules("b.com##.ad:style(padding-bottom: 10px)");

  GURL tab_url =
      embedded_test_server()->GetURL("b.com", "/cosmetic_filtering.html");
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  auto result =
      EvalJs(contents, R"(waitCSSSelector('.ad', 'padding-bottom', '10px'))");
  ASSERT_TRUE(result.is_ok());
  EXPECT_EQ(base::Value(true), result);
}

IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, CosmeticFilteringRemoveStatic) {
  UpdateAdBlockInstanceWithRules(
      "b.com###ad-banner:remove()\n"
      "b.com##.whatever:remove()");

  GURL tab_url =
      embedded_test_server()->GetURL("b.com", "/cosmetic_filtering.html");
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  EXPECT_EQ(true, EvalJs(contents, "check('#ad-banner', existence(false))"));
}

IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, CosmeticFilteringRemoveDynamic) {
  UpdateAdBlockInstanceWithRules("b.com##.blockme:remove()");

  GURL tab_url =
      embedded_test_server()->GetURL("b.com", "/cosmetic_filtering.html");
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  auto result = EvalJs(contents,
                       "addElementsDynamically();\n"
                       "wait('.dontblockme', existence(true)).then(() =>"
                       "wait('.blockme', existence(false)))");
  ASSERT_TRUE(result.is_ok());
  EXPECT_EQ(base::Value(true), result);
}

IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, CosmeticFilteringRemoveAttribute) {
  UpdateAdBlockInstanceWithRules(
      "b.com##.ad img:remove-attr(something)\n"
      "b.com##.ad img:remove-attr(src)\n"
      "b.com##.ad img:remove-attr(nothing)\n"
      "b.com##img:remove-attr(whatever)");

  GURL tab_url =
      embedded_test_server()->GetURL("b.com", "/cosmetic_filtering.html");
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  EXPECT_EQ(true, EvalJs(contents, "check('.ad img', attributes(['alt']))"));

  // Sanity check selector
  EXPECT_EQ(
      true,
      EvalJs(contents, "check('#relative-url-div img', attributes(['src']))"));
}

IN_PROC_BROWSER_TEST_F(AdBlockServiceTest,
                       CosmeticFilteringRemoveAttributeDynamic) {
  UpdateAdBlockInstanceWithRules("b.com##img.blockme:remove-attr(src)");

  GURL tab_url =
      embedded_test_server()->GetURL("b.com", "/cosmetic_filtering.html");
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  auto result = EvalJs(contents,
                       "addElementsDynamically();\n"
                       "wait('img.blockme', attributes(['class']))");
  ASSERT_TRUE(result.is_ok());
  EXPECT_EQ(base::Value(true), result);
}

IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, CosmeticFilteringRemoveClass) {
  UpdateAdBlockInstanceWithRules(
      "b.com##.ad:remove-class(ghi)\n"
      "b.com##div:remove-class(whatever)");

  GURL tab_url =
      embedded_test_server()->GetURL("b.com", "/cosmetic_filtering.html");
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  EXPECT_EQ(true, EvalJs(contents, "check('.ghi', existence(false))"));
  EXPECT_EQ(true, EvalJs(contents, "check('.ad.jkl', classes(['ad', 'jkl']))"));
}

// `:remove` filters should still function correctly if `$generichide` is active
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, CosmeticFilteringGenerichideRemove) {
  UpdateAdBlockInstanceWithRules(
      "||b.com^$generichide\n"
      "b.com###ad-banner:remove()\n"
      "b.com##.whatever:remove()\n"
      "b.com##.blockme:remove()");

  GURL tab_url =
      embedded_test_server()->GetURL("b.com", "/cosmetic_filtering.html");
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  EXPECT_EQ(true, EvalJs(contents, "check('#ad-banner', existence(false))"));

  auto result = EvalJs(contents,
                       "addElementsDynamically();\n"
                       "wait('.dontblockme', existence(true)).then(() =>"
                       "wait('.blockme', existence(false)))");
  ASSERT_TRUE(result.is_ok());
  EXPECT_EQ(base::Value(true), result);
}

// Test rules overridden by hostname-specific exception rules
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, CosmeticFilteringUnhide) {
  UpdateAdBlockInstanceWithRules(
      "##.ad\n"
      "b.com#@#.ad\n"
      "###ad-banner\n"
      "a.com#@##ad-banner");

  GURL tab_url =
      embedded_test_server()->GetURL("b.com", "/cosmetic_filtering.html");
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  auto result_first =
      EvalJs(contents, R"(waitCSSSelector('.ad', 'display', 'block'))");
  ASSERT_TRUE(result_first.is_ok());
  EXPECT_EQ(base::Value(true), result_first);

  auto result_second =
      EvalJs(contents, R"(waitCSSSelector('#ad-banner', 'display', 'none'))");
  ASSERT_TRUE(result_second.is_ok());
  EXPECT_EQ(base::Value(true), result_second);
}

// Test scriptlet injection that modifies window attributes
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, CosmeticFilteringWindowScriptlet) {
  std::string scriptlet =
      "(function() {"
      "  const send = window.getComputedStyle;"
      "  window.getComputedStyle = function(selector) {"
      "    return { 'color': 'Impossible value' };"
      "  }"
      "})();";
  UpdateAdBlockResources(
      "[{"
      "\"name\": \"hijacktest.js\","
      "\"aliases\": [\"hjt.js\"],"
      "\"kind\": {\"mime\": \"application/javascript\"},"
      "\"content\": \"" +
      base::Base64Encode(scriptlet) + "\"}]");
  UpdateAdBlockInstanceWithRules("b.com##+js(hjt)");

  GURL tab_url =
      embedded_test_server()->GetURL("b.com", "/cosmetic_filtering.html");
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  auto result = EvalJs(
      contents, R"(waitCSSSelector('.ad', 'color', 'Impossible value'))");
  ASSERT_TRUE(result.is_ok());
  EXPECT_EQ(base::Value(true), result);
}

// Test that permissioned scriptlets can only be injected from appropriately
// permissioned lists
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, ScriptletInjectionPermissions) {
  std::string scriptlet =
      "(function() {"
      "  window.success = true;"
      "})();";
  std::string resources =
      "[{"
      "\"name\": \"set-success.js\","
      "\"aliases\": [],"
      "\"kind\": {\"mime\": \"application/javascript\"},"
      "\"permission\": 3,"  // i.e. 0b00000011
      "\"content\": \"" +
      base::Base64Encode(scriptlet) + "\"}]";
  std::string rules = "b.com##+js(set-success)";

  GURL tab_url =
      embedded_test_server()->GetURL("b.com", "/cosmetic_filtering.html");
  content::WebContents* contents;

  UpdateAdBlockResources(resources);
  // Add the list with default (i.e. no) permissions
  UpdateAdBlockInstanceWithRules(rules);

  NavigateToURL(tab_url);
  contents = web_contents();

  {
    auto result = EvalJs(contents, R"(window.success === undefined)");
    EXPECT_EQ(base::Value(true), result);
  }

  // Add a list with different but still insufficient permissions
  AddNewRules(rules, 5, true);

  NavigateToURL(tab_url);
  contents = web_contents();

  {
    auto result = EvalJs(contents, R"(window.success === undefined)");
    EXPECT_EQ(base::Value(true), result);
  }

  // Finally add a list with sufficient permissions
  AddNewRules(rules, 7, true);

  NavigateToURL(tab_url);
  contents = web_contents();

  {
    auto result = EvalJs(contents, R"(window.success)");
    EXPECT_EQ(base::Value(true), result);
  }
}

class ScriptletDebugLogsFlagEnabledTest : public AdBlockServiceTest {
 public:
  ScriptletDebugLogsFlagEnabledTest() {
    feature_list_.InitAndEnableFeature(kBraveAdblockScriptletDebugLogs);
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

// Test that scriptlet injection has access to `canDebug` inside of
// `scriptletGlobals`, and that it is set to `true`.
IN_PROC_BROWSER_TEST_F(ScriptletDebugLogsFlagEnabledTest, CanDebugSetToTrue) {
  std::string scriptlet =
      "(function() {"
      "  if (scriptletGlobals.get('canDebug') && scriptletGlobals.canDebug) {"
      "    window.success = true;"
      "  }"
      "})();";
  UpdateAdBlockResources(
      "[{"
      "\"name\": \"debuggable.js\","
      "\"aliases\": [],"
      "\"kind\": {\"mime\": \"application/javascript\"},"
      "\"content\": \"" +
      base::Base64Encode(scriptlet) + "\"}]");
  UpdateAdBlockInstanceWithRules("b.com##+js(debuggable)");

  GURL tab_url =
      embedded_test_server()->GetURL("b.com", "/cosmetic_filtering.html");
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  EXPECT_EQ(true, EvalJs(contents, R"(window.success)"));
}

// Test scriptlet injection with DeAMP enabled
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, CheckForDeAmpPref) {
  std::string scriptlet =
      "(function() {"
      " if (deAmpEnabled) {"
      "   window.getComputedStyle = function(selector) {"
      "     return { 'color': 'green' };"
      "   }"
      " } else {"
      "   window.getComputedStyle = function(selector) {"
      "     return { 'color': 'red' };"
      "   }"
      " }"
      "})();";
  UpdateAdBlockResources(
      "[{"
      "\"name\": \"deamp.js\","
      "\"aliases\": [\"deamp.js\"],"
      "\"kind\": {\"mime\": \"application/javascript\"},"
      "\"content\": \"" +
      base::Base64Encode(scriptlet) + "\"}]");
  UpdateAdBlockInstanceWithRules("b.*##+js(deamp)");

  GURL url =
      embedded_test_server()->GetURL("b.com", "/cosmetic_filtering.html");
  NavigateToURL(url);
  auto result1 =
      EvalJs(web_contents(), R"(waitCSSSelector('body', 'color', 'green'))");
  ASSERT_TRUE(result1.is_ok());
  EXPECT_EQ(base::Value(true), result1);

  PrefService* prefs = profile()->GetPrefs();
  prefs->SetBoolean(de_amp::kDeAmpPrefEnabled, false);

  web_contents()->GetController().Reload(content::ReloadType::NORMAL, true);
  EXPECT_TRUE(WaitForLoadStop(web_contents()));

  auto result2 =
      EvalJs(web_contents(), R"(waitCSSSelector('body', 'color', 'red'))");
  ASSERT_TRUE(result2.is_ok());
  EXPECT_EQ(base::Value(true), result2);
}

// Test scriptlet injection that modifies window attributes
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, CosmeticFilteringIframeScriptlet) {
  std::string scriptlet =
      "(function() {"
      "  window.JSON.parse = function() { return {} }"
      "})();";
  UpdateAdBlockResources(
      "[{"
      "\"name\": \"hijacktest.js\","
      "\"aliases\": [\"hjt.js\"],"
      "\"kind\": {\"mime\": \"application/javascript\"},"
      "\"content\": \"" +
      base::Base64Encode(scriptlet) + "\"}]");
  UpdateAdBlockInstanceWithRules("b.com##+js(hjt)");

  GURL tab_url =
      embedded_test_server()->GetURL("b.com", "/iframe_messenger.html");
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  ASSERT_EQ(true, EvalJs(contents, "show_ad"));
}

// Test scriptlet injection inside about:blank frames
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest,
                       CosmeticFilteringAboutBlankScriptlet) {
  std::string scriptlet =
      "(function() {"
      "  window.sval = true;"
      "})();";
  UpdateAdBlockResources(
      "[{"
      "\"name\": \"set.js\","
      "\"aliases\": [\"set.js\"],"
      "\"kind\": {\"mime\": \"application/javascript\"},"
      "\"content\": \"" +
      base::Base64Encode(scriptlet) + "\"}]");
  UpdateAdBlockInstanceWithRules("b.com##+js(set)");

  GURL tab_url =
      embedded_test_server()->GetURL("b.com", "/cosmetic_filtering.html");
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  auto result = EvalJs(
      contents, R"(document.getElementById('iframe').contentWindow.sval)");
  EXPECT_EQ(true, result);
}

// Test network blocking initiated from inside about:blank frames
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, NetworkBlockAboutBlank) {
  UpdateAdBlockInstanceWithRules("/ad_banner.png^$1p");

  GURL tab_url =
      embedded_test_server()->GetURL("b.com", "/cosmetic_filtering.html");
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  // Note: window.sval is a promise which will be resolved by `EvalJs`
  auto result = EvalJs(contents, R"(const i = document.getElementById('iframe');
                   const s = i.contentDocument.createElement('script');
                   s.innerText = 'window.sval = fetch("/ad_banner.png").then(() => "fetched").catch(() => "blocked")';
                   i.contentDocument.documentElement.appendChild(s);)");
  ASSERT_TRUE(result.is_ok());

  content::RenderFrameHost* inner_frame = content::FrameMatchingPredicate(
      contents->GetPrimaryPage(),
      base::BindRepeating(content::FrameHasSourceUrl, GURL("about:blank")));

  EXPECT_EQ("blocked", EvalJs(inner_frame, "window.sval"));

  EXPECT_EQ(profile()->GetPrefs()->GetUint64(kAdsBlocked), 1ULL);
}

// Test cosmetic filtering on an element that already has an `!important`
// marker on its `display` style.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest,
                       DISABLED_CosmeticFilteringOverridesImportant) {
  UpdateAdBlockInstanceWithRules("###inline-block-important");

  GURL tab_url =
      embedded_test_server()->GetURL("b.com", "/cosmetic_filtering.html");
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  auto result_first = EvalJs(
      contents,
      R"(waitCSSSelector('#inline-block-important', 'display', 'none'))");
  ASSERT_TRUE(result_first.is_ok());
  EXPECT_EQ(base::Value(true), result_first);
}

// Test cosmetic filtering on an element that already has an `!important`
// marker on its `display` style, from an engine without the first-party
// exception policy.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest,
                       CustomCosmeticFilteringOverridesImportant) {
  UpdateCustomAdBlockInstanceWithRules("###inline-block-important");

  GURL tab_url =
      embedded_test_server()->GetURL("b.com", "/cosmetic_filtering.html");
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  auto result_first = EvalJs(
      contents,
      R"(waitCSSSelector('#inline-block-important', 'display', 'none'))");
  ASSERT_TRUE(result_first.is_ok());
  EXPECT_EQ(base::Value(true), result_first);
}

// Test `has-text` procedural filters in standard blocking mode
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest,
                       ProceduralFilterHasTextStandardBlocking) {
  DisableAggressiveMode();

  UpdateAdBlockInstanceWithRules(
      "a.com##.string-cases > div:has-text(hide me)\n"
      "a.com##.regex-cases > div:has-text(/should be [a-z]{6}\\./)\n"
      "a.com##.items:has-text(Sponsored)\n"
      "a.com##.items2:has-text(Sponsored) + .container:has-text(Ad)");

  GURL tab_url =
      embedded_test_server()->GetURL("a.com", "/cosmetic_filtering.html");
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  {
    auto result = EvalJs(
        contents,
        R"(waitCSSSelector('#procedural-filter-has-text [data-expect]', 'display', 'block'))");
    ASSERT_TRUE(result.is_ok());
    EXPECT_EQ(base::Value(true), result);
  }
}

// Test `has-text` procedural filters
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, ProceduralFilterHasText) {
  UpdateAdBlockInstanceWithRules(
      "a.com##.string-cases > div:has-text(hide me)\n"
      "a.com##.regex-cases > div:has-text(/should be [a-z]{6}\\./)\n"
      "a.com##.items:has-text(Sponsored)\n"
      "a.com##.items2:has-text(Sponsored) + .container:has-text(Ad)");

  GURL tab_url =
      embedded_test_server()->GetURL("a.com", "/cosmetic_filtering.html");
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  {
    auto result = EvalJs(
        contents,
        R"(waitCSSSelector('#procedural-filter-has-text [data-expect="hidden"]', 'display', 'none'))");
    ASSERT_TRUE(result.is_ok());
    EXPECT_EQ(base::Value(true), result);
  }

  {
    auto result = EvalJs(
        contents,
        R"(waitCSSSelector('#procedural-filter-has-text [data-expect="visible"]', 'display', 'block'))");
    ASSERT_TRUE(result.is_ok());
    EXPECT_EQ(base::Value(true), result);
  }
}

// Test procedural filters matching child of dynamically added element
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest,
                       ProceduralFilterDynamicAddedChildHasText) {
  UpdateAdBlockInstanceWithRules(
      "a.com##.procedural-filter-child-node-class:has-text(View in App)");

  GURL tab_url =
      embedded_test_server()->GetURL("a.com", "/cosmetic_filtering.html");
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  auto result = EvalJs(contents,
                       R"(
      addElementWithChildDynamically();
      waitCSSSelector('.procedural-filter-child-node-class', 'display', 'none')
    )");
  ASSERT_TRUE(result.is_ok());
  EXPECT_EQ(base::Value(true), result);
}

// Test `matches-attr` procedural filters
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, ProceduralFilterMatchesAttr) {
  UpdateAdBlockInstanceWithRules(
      "a.com##:matches-attr(\"testing\")\n"
      "a.com##:matches-attr(\"test-attr\"=\"test-value\")\n"
      "a.com##:matches-attr(\"/test-y.{2}-attr/\"=\"/test-y[a-z]s-value/\")");

  GURL tab_url =
      embedded_test_server()->GetURL("a.com", "/cosmetic_filtering.html");
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  {
    auto result = EvalJs(
        contents,
        R"(waitCSSSelector('#procedural-filter-matches-attr [data-expect="hidden"]', 'display', 'none'))");
    ASSERT_TRUE(result.is_ok());
    EXPECT_EQ(base::Value(true), result);
  }

  {
    auto result = EvalJs(
        contents,
        R"(waitCSSSelector('#procedural-filter-matches-attr [data-expect="visible"]', 'display', 'block'))");
    ASSERT_TRUE(result.is_ok());
    EXPECT_EQ(base::Value(true), result);
  }
}

// Test `matches-css` procedural filters
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, ProceduralFilterMatchesCss) {
  UpdateAdBlockInstanceWithRules(
      "a.com##:matches-css(opacity: 0.9)\n"
      "a.com##:matches-css(clear: /t$/)\n"
      "a.com##:matches-css-before(display: inline-block)\n"
      "a.com##:matches-css-before(content:\"advertisement\")");

  GURL tab_url =
      embedded_test_server()->GetURL("a.com", "/cosmetic_filtering.html");
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  {
    auto result = EvalJs(
        contents,
        R"(waitCSSSelector('#procedural-filter-matches-css [data-expect="hidden"]', 'display', 'none'))");
    ASSERT_TRUE(result.is_ok());
    EXPECT_EQ(base::Value(true), result);
  }

  {
    auto result = EvalJs(
        contents,
        R"(waitCSSSelector('#procedural-filter-matches-css [data-expect="visible"]', 'display', 'block'))");
    ASSERT_TRUE(result.is_ok());
    EXPECT_EQ(base::Value(true), result);
  }
}

// Test `matches-path` procedural filters
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, ProceduralFilterMatchesPath) {
  UpdateAdBlockInstanceWithRules(
      "a.com##section .positive-string-case "
      "p.odd:matches-path(cosmetic_filtering.html)\n"
      "a.com##:matches-path(/c[aeiou]smetic\\_[a-z]{9}/) section "
      ".positive-regex-case p.odd\n"
      "a.com##section .negative-case:matches-path(/some-other-page.html)\n"
      "a.com##:matches-path(😎) section .positive-unicode-case p.odd");

  GURL::Replacements replacements;
  replacements.SetQueryStr("😎");
  GURL tab_url = embedded_test_server()
                     ->GetURL("a.com", "/cosmetic_filtering.html")
                     .ReplaceComponents(replacements);
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  {
    auto result = EvalJs(
        contents,
        R"(waitCSSSelector('#procedural-filter-matches-path [data-expect="hidden"]', 'display', 'none'))");
    ASSERT_TRUE(result.is_ok());
    EXPECT_EQ(base::Value(true), result);
  }

  {
    auto result = EvalJs(
        contents,
        R"(waitCSSSelector('#procedural-filter-matches-path [data-expect="visible"]', 'display', 'block'))");
    ASSERT_TRUE(result.is_ok());
    EXPECT_EQ(base::Value(true), result);
  }
}

// Test `min-text-length` procedural filters
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, ProceduralFilterMinTextLength) {
  UpdateAdBlockInstanceWithRules("a.com##p:min-text-length(50)");

  GURL tab_url =
      embedded_test_server()->GetURL("a.com", "/cosmetic_filtering.html");
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  {
    auto result = EvalJs(
        contents,
        R"(waitCSSSelector('#procedural-filter-min-text-length [data-expect="hidden"]', 'display', 'none'))");
    ASSERT_TRUE(result.is_ok());
    EXPECT_EQ(base::Value(true), result);
  }

  {
    auto result = EvalJs(
        contents,
        R"(waitCSSSelector('#procedural-filter-min-text-length [data-expect="visible"]', 'display', 'block'))");
    ASSERT_TRUE(result.is_ok());
    EXPECT_EQ(base::Value(true), result);
  }
}

// Test `upward` procedural filters
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, ProceduralFilterUpward) {
  UpdateAdBlockInstanceWithRules(
      "a.com##.string-tests em.target:upward(div.needle)\n"
      "a.com##.int-tests "
      "em.target:upward(2):matches-attr(test-needle=\"true\")");

  GURL tab_url =
      embedded_test_server()->GetURL("a.com", "/cosmetic_filtering.html");
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  {
    auto result = EvalJs(
        contents,
        R"(waitCSSSelector('#procedural-filter-upward [data-expect="hidden"]', 'display', 'none'))");
    ASSERT_TRUE(result.is_ok());
    EXPECT_EQ(base::Value(true), result);
  }

  {
    auto result = EvalJs(
        contents,
        R"(waitCSSSelector('#procedural-filter-upward [data-expect="visible"]', 'display', 'block'))");
    ASSERT_TRUE(result.is_ok());
    EXPECT_EQ(base::Value(true), result);
  }
}

// Test `xpath` procedural filters
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, ProceduralFilterXpath) {
  UpdateAdBlockInstanceWithRules(
      "a.com##:xpath(//div[@class='no-subject-case']/p[@class='odd'])\n"
      "a.com##div.with-subject-case:xpath(p[@class='even'])");

  GURL tab_url =
      embedded_test_server()->GetURL("a.com", "/cosmetic_filtering.html");
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  {
    auto result = EvalJs(
        contents,
        R"(waitCSSSelector('#procedural-filter-xpath [data-expect="hidden"]', 'display', 'none'))");
    ASSERT_TRUE(result.is_ok());
    EXPECT_EQ(base::Value(true), result);
  }

  {
    auto result = EvalJs(
        contents,
        R"(waitCSSSelector('#procedural-filter-xpath [data-expect="visible"]', 'display', 'block'))");
    ASSERT_TRUE(result.is_ok());
    EXPECT_EQ(base::Value(true), result);
  }
}

class CookieListPrefObserver {
 public:
  explicit CookieListPrefObserver(PrefService* local_state) {
    pref_change_registrar_.Init(local_state);
    pref_change_registrar_.Add(
        brave_shields::prefs::kAdBlockRegionalFilters,
        base::BindRepeating(&CookieListPrefObserver::OnUpdated,
                            base::Unretained(this)));
  }
  ~CookieListPrefObserver() = default;

  CookieListPrefObserver(const CookieListPrefObserver& other) = delete;
  CookieListPrefObserver& operator=(const CookieListPrefObserver& other) =
      delete;

  void Wait() { run_loop_.Run(); }

 private:
  void OnUpdated() { run_loop_.Quit(); }

  base::RunLoop run_loop_;
  PrefChangeRegistrar pref_change_registrar_;
};

// Test that the `brave-adblock-default-1p-blocking` flag forces the Cookie
// List UUID to be enabled, until manually enabled and then disabled again.
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, ListEnabled) {
  InstallRegionalAdBlockComponent(brave_shields::kCookieListUuid, false);

  {
    const auto lists = component_service_manager()->GetRegionalLists();
    // Although never explicitly enabled, it should be presented as enabled by
    // default at first.
    ASSERT_EQ(1UL, lists.size());
    EXPECT_EQ(lists[0].GetDict().FindBool("enabled"), true);
  }

  // Disable the filter list.
  {
    CookieListPrefObserver pref_observer(local_state());
    component_service_manager()->EnableFilterList(
        brave_shields::kCookieListUuid, false);
    pref_observer.Wait();
  }

  {
    const auto lists = component_service_manager()->GetRegionalLists();
    // It should be actually disabled now.
    ASSERT_EQ(1UL, lists.size());
    EXPECT_EQ(lists[0].GetDict().FindBool("enabled"), false);
  }
}

// Content Picker and the context menu are disabled for Android.
#if !BUILDFLAG(IS_ANDROID)
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, ContentPicker) {
  const GURL tab_url =
      embedded_test_server()->GetURL("a.com", "/cosmetic_filtering.html");
  NavigateToURL(tab_url);
  static constexpr char kPickerIsInjected[] =
      "[...document.querySelectorAll('div[style*=\"z-index: "
      "2147483647\"]')].filter(div => div.childNodes.length === 0 && "
      "div.attributes.length === 1)[0] !== undefined";
  ASSERT_FALSE(
      content::EvalJs(web_contents(), kPickerIsInjected).ExtractBool());

  const auto click_menu = [&]() {
    content::ContextMenuParams params;
    params.page_url = tab_url;
    TestRenderViewContextMenu menu(*web_contents()->GetPrimaryMainFrame(),
                                   params);
    menu.Init();
    EXPECT_TRUE(menu.IsItemEnabled(IDC_ADBLOCK_CONTEXT_BLOCK_ELEMENTS));
    menu.ExecuteCommand(IDC_ADBLOCK_CONTEXT_BLOCK_ELEMENTS, 0);
  };

  click_menu();

  ASSERT_TRUE(content::EvalJs(web_contents(), kPickerIsInjected).ExtractBool());

  EXPECT_TRUE(content::EvalJs(web_contents(),
                              "checkSelector('#ad-banner', 'display', 'block')")
                  .ExtractBool());

  // Emulate selecting some element and clicking `Create` button.
  ASSERT_TRUE(content::ExecJs(web_contents(),
                              "cf_worker.addSiteCosmeticFilter('#ad-banner')",
                              content::EXECUTE_SCRIPT_DEFAULT_OPTIONS,
                              ISOLATED_WORLD_ID_BRAVE_INTERNAL));

  // Reload the page and check the selector is blocked by the new rule.
  NavigateToURL(tab_url);
  WaitForSelectorBlocked(web_contents(), "#ad-banner");
  EXPECT_FALSE(
      content::EvalJs(web_contents(), kPickerIsInjected).ExtractBool());

  click_menu();
  // Emulate clicking `Manage filters`.
  ASSERT_TRUE(content::ExecJs(web_contents(), "cf_worker.manageCustomFilters()",
                              content::EXECUTE_SCRIPT_DEFAULT_OPTIONS,
                              ISOLATED_WORLD_ID_BRAVE_INTERNAL));

  ASSERT_EQ(2, browser()->tab_strip_model()->count());
  ASSERT_TRUE(content::WaitForLoadStop(web_contents()));
  EXPECT_EQ(web_contents()->GetLastCommittedURL(),
            "chrome://settings/shields/filters");

  ShieldsDown(tab_url);
  NavigateToURL(tab_url);
  {
    content::ContextMenuParams params;
    params.page_url = tab_url;
    TestRenderViewContextMenu menu(*web_contents()->GetPrimaryMainFrame(),
                                   params);
    menu.Init();
    // No menu item if Shields are down.
    EXPECT_FALSE(menu.IsItemEnabled(IDC_ADBLOCK_CONTEXT_BLOCK_ELEMENTS));
  }
}

IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, ContentPickerRejectsScriptlets) {
  const GURL tab_url =
      embedded_test_server()->GetURL("a.com", "/cosmetic_filtering.html");
  NavigateToURL(tab_url);

  content::ContextMenuParams params;
  params.page_url = tab_url;
  TestRenderViewContextMenu menu(*web_contents()->GetPrimaryMainFrame(),
                                 params);
  menu.Init();
  menu.ExecuteCommand(IDC_ADBLOCK_CONTEXT_BLOCK_ELEMENTS, 0);

  // Messages on the same pipe are ordered, so once the valid rule is saved
  // the scriptlet rules have been processed too.
  ASSERT_TRUE(content::ExecJs(
      web_contents(),
      "cf_worker.addSiteCosmeticFilter('+js(set-constant, a, 1)');"
      "cf_worker.addSiteCosmeticFilter('  +js(set-constant, b, 1)');"
      "cf_worker.addSiteCosmeticFilter('#ad-banner');",
      content::EXECUTE_SCRIPT_DEFAULT_OPTIONS,
      ISOLATED_WORLD_ID_BRAVE_INTERNAL));

  ASSERT_TRUE(base::test::RunUntil([&]() {
    return local_state()
        ->GetString(brave_shields::prefs::kAdBlockCustomFilters)
        .contains("a.com###ad-banner");
  }));
  EXPECT_FALSE(local_state()
                   ->GetString(brave_shields::prefs::kAdBlockCustomFilters)
                   .contains("+js("));
}

IN_PROC_BROWSER_TEST_F(AdBlockServiceTest,
                       ContentPickerInPrivateModeIsNotAvailableByDefault) {
  const GURL tab_url =
      embedded_test_server()->GetURL("a.com", "/cosmetic_filtering.html");
  BrowserWindowInterface* private_browser = CreateIncognitoBrowser();
  ASSERT_TRUE(ui_test_utils::NavigateToURL(private_browser, tab_url));
  content::WebContents* contents =
      private_browser->tab_strip_model()->GetActiveWebContents();

  content::ContextMenuParams params;
  params.page_url = tab_url;
  TestRenderViewContextMenu menu(*contents->GetPrimaryMainFrame(), params);
  menu.Init();
  EXPECT_FALSE(menu.IsItemEnabled(IDC_ADBLOCK_CONTEXT_BLOCK_ELEMENTS));
}

IN_PROC_BROWSER_TEST_F(AdBlockServiceTest,
                       ContentPickerInPrivateModeCanBeEnabled) {
  brave_shields::SetAllowElementBlockerInPrivateModeEnabled(local_state(),
                                                            true);
  const GURL tab_url =
      embedded_test_server()->GetURL("a.com", "/cosmetic_filtering.html");
  BrowserWindowInterface* private_browser = CreateIncognitoBrowser();
  ASSERT_TRUE(ui_test_utils::NavigateToURL(private_browser, tab_url));
  content::WebContents* contents =
      private_browser->tab_strip_model()->GetActiveWebContents();

  content::ContextMenuParams params;
  params.page_url = tab_url;
  TestRenderViewContextMenu menu(*contents->GetPrimaryMainFrame(), params);
  menu.Init();
  EXPECT_TRUE(menu.IsItemEnabled(IDC_ADBLOCK_CONTEXT_BLOCK_ELEMENTS));
}

#endif  // !BUILDFLAG(IS_ANDROID)

class AdBlockServiceTestJsPerformance : public AdBlockServiceTest {
 public:
  AdBlockServiceTestJsPerformance() {
    feature_list_.InitWithFeaturesAndParameters(
        {{kCosmeticFilteringJsPerformance,
          {{"subframes_first_query_delay_ms", "3000"},
           {"switch_to_polling_threshold", "500"},
           {"fetch_throttling_ms", "2000"}}}},
        {});
  }

  void AddDivsWithDynamicClasses(const content::ToRenderFrameHost& target,
                                 int start_number,
                                 int end_number) const {
    static constexpr char kTemplate[] = R"(
    for (let i = $1; i <= $2; i++) {
      const e = document.createElement('div');
      e.className = 'div-class-' + i;
      document.documentElement.appendChild(e);
    })";
    ASSERT_TRUE(content::ExecJs(
        target, content::JsReplace(kTemplate, start_number, end_number)));
  }

  void NonBlockingDelay(base::TimeDelta delay) {
    base::RunLoop run_loop(base::RunLoop::Type::kNestableTasksAllowed);
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE, run_loop.QuitWhenIdleClosure(), delay);
    run_loop.Run();
  }

 public:
  base::test::ScopedFeatureList feature_list_;
};

IN_PROC_BROWSER_TEST_F(AdBlockServiceTestJsPerformance,
                       CosmeticFilteringDynamic) {
  UpdateAdBlockInstanceWithRules(
      "##.div-class-100\n##.div-class-500\n##.div-class-1000");

  GURL tab_url =
      embedded_test_server()->GetURL("a.com", "/cosmetic_filtering.html");
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  // This elements will be check by initial DOM lookup (startObserving()).
  AddDivsWithDynamicClasses(contents, 1, 1);
  EXPECT_TRUE(
      EvalJs(contents, "checkSelector('.div-class-1', 'display', 'block')")
          .ExtractBool());

  // This elements will be check by the mutation observer (without delay).
  AddDivsWithDynamicClasses(contents, 2, 200);
  WaitForSelectorBlocked(contents, ".div-class-100");

  // This elements will be check by mutation observer after throttling delay.
  AddDivsWithDynamicClasses(contents, 201, 500);
  // Wait fetch_throttling_ms/2 to verify that throttling works correctly.
  NonBlockingDelay(base::Milliseconds(1000));
  EXPECT_TRUE(
      EvalJs(contents, "checkSelector('.div-class-500', 'display', 'block')")
          .ExtractBool());

  // Verify that it will be blocked after the delay is finished.
  WaitForSelectorBlocked(contents, ".div-class-500");

  // Add more elements to trigger switch to DOM selector polling (see
  // UseSelectorsPolling()).
  AddDivsWithDynamicClasses(contents, 501, 1000);
  WaitForSelectorBlocked(contents, ".div-class-1000");
  EXPECT_TRUE(
      EvalJs(contents, "checkSelector('.div-class-999', 'display', 'block')")
          .ExtractBool());
}

IN_PROC_BROWSER_TEST_F(AdBlockServiceTestJsPerformance,
                       CosmeticFilteringSubframeDynamic) {
  UpdateAdBlockInstanceWithRules("##.div-class-500");

  GURL tab_url =
      embedded_test_server()->GetURL("a.com", "/cosmetic_filtering.html");
  NavigateToURL(tab_url);

  content::WebContents* contents = web_contents();

  content::NavigateIframeToURL(
      contents, "iframe",
      embedded_test_server()->GetURL("frame.com", "/cosmetic_filtering.html"));

  auto* iframe = ChildFrameAt(contents, 0);
  ASSERT_TRUE(iframe);

  AddDivsWithDynamicClasses(iframe, 1, 500);
  // Disable the checkSelector() delay.
  EXPECT_TRUE(content::ExecJs(iframe, "didWait = true"));

  // Verify subframes_first_query_delay_ms delay.
  // Wait some time less than subframes_first_query_delay_ms and check the
  // selector is still visible.
  NonBlockingDelay(base::Milliseconds(100));

  EXPECT_TRUE(
      EvalJs(iframe, "checkSelector('.div-class-500', 'display', 'block')")
          .ExtractBool());

  // Should be blocked after the delay ended.
  WaitForSelectorBlocked(iframe, ".div-class-500");

  // Verify that other selectors are visible:
  EXPECT_TRUE(
      EvalJs(iframe, "checkSelector('.div-class-499', 'display', 'block')")
          .ExtractBool());
}

#if BUILDFLAG(ENABLE_SPEEDREADER) && !BUILDFLAG(IS_ANDROID)
IN_PROC_BROWSER_TEST_F(AdBlockServiceTest, NoCosmeticFiltersOnSpeedreaderPage) {
  UpdateAdBlockInstanceWithRules(
      "##body,html:style(overflow: auto !important;");

  auto* speedreader_service =
      speedreader::SpeedreaderServiceFactory::GetForBrowserContext(
          browser()->GetProfile());
  speedreader_service->SetAllowedForAllReadableSites(true);
  const GURL url = embedded_test_server()->GetURL(
      "a.com", "/speedreader/article/simple.html");
  NavigateToURL(url);

  const auto& web_prefs = web_contents()->GetOrCreateWebPreferences();
  EXPECT_TRUE(web_prefs.page_in_reader_mode);

  EXPECT_EQ("visible",
            EvalJs(web_contents(), "getComputedStyle(document.body).overflow")
                .ExtractString());
}
#endif

class AdblockOnlyModeFilterListsTest : public AdBlockServiceTest {
 public:
  AdblockOnlyModeFilterListsTest() {
    feature_list_.InitWithFeatures(
        {brave_shields::features::kAdblockOnlyMode,
         brave_shields::features::kBraveAdblockShowHiddenComponents},
        {});
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

IN_PROC_BROWSER_TEST_F(AdblockOnlyModeFilterListsTest,
                       CookieListDisabledByAdblockOnlyMode) {
  InstallRegionalAdBlockComponent(brave_shields::kCookieListUuid, true);

  // Adblock-Only mode is disabled by default, so all filter lists are enabled.
  {
    EXPECT_TRUE(component_service_manager()->IsFilterListEnabled(
        brave_shields::kDefaultAdblockFiltersListUuid));
    EXPECT_TRUE(component_service_manager()->IsFilterListEnabled(
        brave_shields::kCookieListUuid));

    const auto lists = component_service_manager()->GetRegionalLists();
    ASSERT_EQ(2UL, lists.size());
    EXPECT_EQ(lists[0].GetDict().FindBool("enabled"), true);
    EXPECT_EQ(lists[1].GetDict().FindBool("enabled"), true);
  }

  // Enable Adblock-Only mode and check if lists other than default are
  // disabled.
  {
    local_state()->SetBoolean(brave_shields::prefs::kAdBlockOnlyModeEnabled,
                              true);

    EXPECT_TRUE(component_service_manager()->IsFilterListEnabled(
        brave_shields::kDefaultAdblockFiltersListUuid));
    EXPECT_FALSE(component_service_manager()->IsFilterListEnabled(
        brave_shields::kCookieListUuid));

    const auto lists = component_service_manager()->GetRegionalLists();
    ASSERT_EQ(2UL, lists.size());
    EXPECT_EQ(lists[0].GetDict().FindBool("enabled"), true);
    EXPECT_EQ(lists[1].GetDict().FindBool("enabled"), false);
  }

  // Disable Adblock-Only mode and check that all filter lists are enabled.
  {
    local_state()->SetBoolean(brave_shields::prefs::kAdBlockOnlyModeEnabled,
                              false);

    EXPECT_TRUE(component_service_manager()->IsFilterListEnabled(
        brave_shields::kDefaultAdblockFiltersListUuid));
    EXPECT_TRUE(component_service_manager()->IsFilterListEnabled(
        brave_shields::kCookieListUuid));

    const auto lists = component_service_manager()->GetRegionalLists();
    ASSERT_EQ(2UL, lists.size());
    EXPECT_EQ(lists[0].GetDict().FindBool("enabled"), true);
    EXPECT_EQ(lists[1].GetDict().FindBool("enabled"), true);
  }
}

IN_PROC_BROWSER_TEST_F(AdblockOnlyModeFilterListsTest,
                       DefaultAdblockFilterListEnabledByAdblockOnlyMode) {
  // Disable the default adblock filter list
  component_service_manager()->EnableFilterList(
      brave_shields::kDefaultAdblockFiltersListUuid, false);

  // Check that the default adblock filter list is disabled.
  {
    EXPECT_FALSE(component_service_manager()->IsFilterListEnabled(
        brave_shields::kDefaultAdblockFiltersListUuid));

    const auto lists = component_service_manager()->GetRegionalLists();
    ASSERT_EQ(1UL, lists.size());
    EXPECT_EQ(lists[0].GetDict().FindBool("enabled"), false);
  }

  // Enable Adblock-Only mode and check that the default adblock filter list is
  // enabled.
  {
    local_state()->SetBoolean(brave_shields::prefs::kAdBlockOnlyModeEnabled,
                              true);

    EXPECT_TRUE(component_service_manager()->IsFilterListEnabled(
        brave_shields::kDefaultAdblockFiltersListUuid));

    const auto lists = component_service_manager()->GetRegionalLists();
    ASSERT_EQ(1UL, lists.size());
    EXPECT_EQ(lists[0].GetDict().FindBool("enabled"), true);
  }

  // Disable Adblock-Only mode and check that the default adblock filter list is
  // disabled.
  {
    local_state()->SetBoolean(brave_shields::prefs::kAdBlockOnlyModeEnabled,
                              false);

    EXPECT_FALSE(component_service_manager()->IsFilterListEnabled(
        brave_shields::kDefaultAdblockFiltersListUuid));
    EXPECT_TRUE(component_service_manager()->IsFilterListEnabled(
        brave_shields::kCookieListUuid));

    const auto lists = component_service_manager()->GetRegionalLists();
    ASSERT_EQ(1UL, lists.size());
    EXPECT_EQ(lists[0].GetDict().FindBool("enabled"), false);
  }
}

class AdblockOnlyModeFilterListsWithFeatureDisabledTest
    : public AdBlockServiceTest {
 public:
  AdblockOnlyModeFilterListsWithFeatureDisabledTest() {
    feature_list_.InitAndDisableFeature(
        brave_shields::features::kAdblockOnlyMode);
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

IN_PROC_BROWSER_TEST_F(AdblockOnlyModeFilterListsWithFeatureDisabledTest,
                       CookieListNotDisabled) {
  InstallRegionalAdBlockComponent(brave_shields::kCookieListUuid, true);

  // Check filters lists before Adblock-Only mode preference is enabled.
  {
    EXPECT_TRUE(component_service_manager()->IsFilterListEnabled(
        brave_shields::kDefaultAdblockFiltersListUuid));
    EXPECT_TRUE(component_service_manager()->IsFilterListEnabled(
        brave_shields::kCookieListUuid));

    const auto lists = component_service_manager()->GetRegionalLists();
    ASSERT_EQ(1UL, lists.size());
    EXPECT_EQ(lists[0].GetDict().FindBool("enabled"), true);
  }

  // Enabling Adblock-Only mode preference does not affect filters lists
  // because the feature is disabled.
  {
    local_state()->SetBoolean(brave_shields::prefs::kAdBlockOnlyModeEnabled,
                              true);

    EXPECT_TRUE(component_service_manager()->IsFilterListEnabled(
        brave_shields::kDefaultAdblockFiltersListUuid));
    EXPECT_TRUE(component_service_manager()->IsFilterListEnabled(
        brave_shields::kCookieListUuid));

    const auto lists = component_service_manager()->GetRegionalLists();
    ASSERT_EQ(1UL, lists.size());
    EXPECT_EQ(lists[0].GetDict().FindBool("enabled"), true);
  }
}

namespace {

// Observe the real embedder boundaries through which worker factories and
// WebSockets obtain their captured key. No content internals are used.
class WorkerOriginBrowserClient : public BraveContentBrowserClient {
 public:
  // Emulate a registration written by a browser without the storage field.
  bool omit_worker_context = false;

  std::optional<std::string> SerializeWorkerContext(
      const base::SupportsUserData::Data* context) override {
    if (omit_worker_context) {
      return std::nullopt;
    }
    return BraveContentBrowserClient::SerializeWorkerContext(context);
  }

  std::vector<GURL> factory_keys;
  std::vector<GURL> socket_keys;

  void WillCreateURLLoaderFactoryWithContext(
      content::BrowserContext* browser_context,
      content::RenderFrameHost* frame,
      int render_process_id,
      URLLoaderFactoryType type,
      const url::Origin& request_initiator,
      const net::IsolationInfo& isolation_info,
      std::optional<int64_t> navigation_id,
      ukm::SourceIdObj ukm_source_id,
      network::URLLoaderFactoryBuilder& factory_builder,
      mojo::PendingRemote<network::mojom::TrustedURLLoaderHeaderClient>*
          header_client,
      bool* bypass_redirect_checks,
      bool* disable_secure_dns,
      network::mojom::URLLoaderFactoryOverridePtr* factory_override,
      scoped_refptr<base::SequencedTaskRunner> navigation_response_task_runner,
      bool is_for_network_service,
      content::NavigationHandle* committing_document,
      const base::SupportsUserData::Data* worker_context) override {
    if (request_initiator.host() == "c.com" &&
        (type == URLLoaderFactoryType::kWorkerMainResource ||
         type == URLLoaderFactoryType::kWorkerSubResource ||
         type == URLLoaderFactoryType::kServiceWorkerScript ||
         type == URLLoaderFactoryType::kServiceWorkerSubResource)) {
      const auto origin =
          brave_shields::ShieldsSettingsOrigin::ForURLLoaderFactory(
              frame, type, committing_document, worker_context);
      EXPECT_TRUE(origin);
      if (origin) {
        factory_keys.push_back(origin->GetURL());
      }
    }
    BraveContentBrowserClient::WillCreateURLLoaderFactoryWithContext(
        browser_context, frame, render_process_id, type, request_initiator,
        isolation_info, navigation_id, ukm_source_id, factory_builder,
        header_client, bypass_redirect_checks, disable_secure_dns,
        factory_override, std::move(navigation_response_task_runner),
        is_for_network_service, committing_document, worker_context);
  }

  void CreateWebSocketWithFrameId(
      content::RenderFrameHost* frame,
      content::ContentBrowserClient::WebSocketFactory factory,
      const GURL& url,
      const net::SiteForCookies& site_for_cookies,
      const std::optional<std::string>& user_agent,
      mojo::PendingRemote<network::mojom::WebSocketHandshakeClient>
          handshake_client,
      content::ContentBrowserClient::WebSocketOptions options,
      int process_id,
      const url::Origin& initiator_origin,
      const net::IsolationInfo& isolation_info,
      const base::SupportsUserData::Data* worker_context) override {
    if (initiator_origin.host() == "c.com") {
      socket_keys.push_back(
          brave_shields::ShieldsSettingsOrigin::ForWorkerContext(worker_context)
              .GetURL());
    }
    BraveContentBrowserClient::CreateWebSocketWithFrameId(
        frame, std::move(factory), url, site_for_cookies, user_agent,
        std::move(handshake_client), std::move(options), process_id,
        initiator_origin, isolation_info, worker_context);
  }
};

enum class OriginWorkerType { kDedicated, kShared, kService };

}  // namespace

class AdBlockWorkerOriginTest
    : public AdBlockServiceTest,
      public testing::WithParamInterface<OriginWorkerType> {
 public:
  void SetUpOnMainThread() override {
    https_server_.RegisterRequestHandler(base::BindRepeating(
        [](const net::test_server::HttpRequest& request)
            -> std::unique_ptr<net::test_server::HttpResponse> {
          if (request.relative_url != "/shields_origin_worker.js") {
            return nullptr;
          }
          auto response =
              std::make_unique<net::test_server::BasicHttpResponse>();
          response->set_content_type("application/javascript");
          response->set_content(R"(
            let connections = 0;
            async function run(url) {
              if (url === 'connections') return connections;
              if (url.startsWith('wss:')) {
                return new Promise(resolve => {
                  const socket = new WebSocket(url);
                  socket.onopen = () => { socket.close(); resolve(true); };
                  socket.onerror = () => resolve(false);
                });
              }
              await fetch(url, {mode: 'no-cors'});
              return true;
            }
            function handle(event, port) {
              const done = run(event.data).then(
                value => port.postMessage(value),
                () => port.postMessage(false));
              if (event.waitUntil) event.waitUntil(done);
            }
            onmessage = event => handle(event, event.ports[0]);
            onconnect = event => {
              ++connections;
              const port = event.ports[0];
              port.onmessage = event => handle(event, port);
              port.start();
            };
          )");
          return response;
        }));
    AdBlockServiceTest::SetUpOnMainThread();
    client_ = std::make_unique<WorkerOriginBrowserClient>();
    original_client_ = content::SetBrowserClientForTesting(client_.get());
  }

  void TearDownOnMainThread() override {
    content::SetBrowserClientForTesting(original_client_);
    client_.reset();
    AdBlockServiceTest::TearDownOnMainThread();
  }

 protected:
  void StartWorker(content::RenderFrameHost* frame) {
    const GURL script =
        https_server_.GetURL("c.com", "/shields_origin_worker.js");
    switch (GetParam()) {
      case OriginWorkerType::kDedicated:
        ASSERT_TRUE(
            ExecJs(frame, content::JsReplace(
                              "window.originWorker = new Worker($1)", script)));
        break;
      case OriginWorkerType::kShared:
        ASSERT_TRUE(ExecJs(
            frame,
            content::JsReplace("window.originWorker = new SharedWorker($1); "
                               "originWorker.port.start()",
                               script)));
        break;
      case OriginWorkerType::kService:
        ASSERT_TRUE(ExecJs(frame, content::JsReplace(R"(
          (async () => {
            await navigator.serviceWorker.register($1);
            const registration = await navigator.serviceWorker.ready;
            window.originWorker = registration.active;
          })()
        )",
                                                     script)));
        break;
    }
  }

  void RequestFromWorker(content::RenderFrameHost* frame, const GURL& url) {
    ASSERT_EQ(true, EvalJs(frame, content::JsReplace(R"(
      new Promise(resolve => {
        if (originWorker.port) {
          originWorker.port.onmessage = event => resolve(event.data);
          originWorker.port.postMessage($1);
        } else {
          const channel = new MessageChannel();
          channel.port1.onmessage = event => resolve(event.data);
          originWorker.postMessage($1, [channel.port2]);
        }
      })
    )",
                                                     url)));
  }

  void ExpectWorkerKeys(const GURL& key) {
    ASSERT_FALSE(client_->factory_keys.empty());
    for (const auto& actual : client_->factory_keys) {
      EXPECT_EQ(key, actual);
    }
    ASSERT_FALSE(client_->socket_keys.empty());
    for (const auto& actual : client_->socket_keys) {
      EXPECT_EQ(key, actual);
    }
  }

  std::unique_ptr<WorkerOriginBrowserClient> client_;
  raw_ptr<content::ContentBrowserClient> original_client_ = nullptr;
};

IN_PROC_BROWSER_TEST_P(AdBlockWorkerOriginTest,
                       InheritedKeySurvivesOpenerClosure) {
  ASSERT_TRUE(content::NavigateToURL(
      web_contents(), https_server_.GetURL("a.com", "/simple.html")));
  auto* opener = web_contents();
  ASSERT_NO_FATAL_FAILURE(
      AddFrame(opener, https_server_.GetURL("b.com", "/simple.html")));
  auto* popup = OpenPopup(content::ChildFrameAt(opener, 0), "about:blank");
  ASSERT_NO_FATAL_FAILURE(
      AddFrame(popup, https_server_.GetURL("c.com", "/simple.html")));
  auto* frame = content::ChildFrameAt(popup, 0);
  ASSERT_NO_FATAL_FAILURE(StartWorker(frame));
  content::WebContentsDestroyedWatcher destroyed(opener);
  opener->ClosePage();
  destroyed.Wait();

  ASSERT_NO_FATAL_FAILURE(
      RequestFromWorker(frame, https_server_.GetURL("c.com", "/simple.html")));
  net::EmbeddedTestServer sockets(net::EmbeddedTestServer::TYPE_HTTPS);
  net::test_server::InstallDefaultWebSocketHandlers(&sockets);
  ASSERT_TRUE(sockets.Start());
  ASSERT_NO_FATAL_FAILURE(RequestFromWorker(
      frame,
      net::test_server::GetWebSocketURL(sockets, "/echo-with-no-extension")));
  ExpectWorkerKeys(https_server_.GetURL("a.com", "/"));
}

// A data: ancestor is not a secure context for service-worker registration.
class AdBlockWorkerDefaultOriginTest : public AdBlockWorkerOriginTest {};

IN_PROC_BROWSER_TEST_P(AdBlockWorkerDefaultOriginTest,
                       InheritedDefaultsSurviveOpenerNavigation) {
  ASSERT_TRUE(content::NavigateToURL(web_contents(),
                                     GURL("data:text/html,<body></body>")));
  auto* opener = web_contents();
  ASSERT_NO_FATAL_FAILURE(
      AddFrame(opener, https_server_.GetURL("b.com", "/simple.html")));
  auto* popup = OpenPopup(content::ChildFrameAt(opener, 0), "about:blank");
  ASSERT_NO_FATAL_FAILURE(
      AddFrame(popup, https_server_.GetURL("c.com", "/simple.html")));
  auto* frame = content::ChildFrameAt(popup, 0);
  ASSERT_NO_FATAL_FAILURE(StartWorker(frame));
  ASSERT_TRUE(content::NavigateToURL(
      opener, https_server_.GetURL("c.com", "/simple.html")));

  ASSERT_NO_FATAL_FAILURE(
      RequestFromWorker(frame, https_server_.GetURL("c.com", "/simple.html")));
  net::EmbeddedTestServer sockets(net::EmbeddedTestServer::TYPE_HTTPS);
  net::test_server::InstallDefaultWebSocketHandlers(&sockets);
  ASSERT_TRUE(sockets.Start());
  ASSERT_NO_FATAL_FAILURE(RequestFromWorker(
      frame,
      net::test_server::GetWebSocketURL(sockets, "/echo-with-no-extension")));
  ExpectWorkerKeys(GURL());
}

INSTANTIATE_TEST_SUITE_P(All,
                         AdBlockWorkerOriginTest,
                         testing::Values(OriginWorkerType::kDedicated,
                                         OriginWorkerType::kShared,
                                         OriginWorkerType::kService));

INSTANTIATE_TEST_SUITE_P(All,
                         AdBlockWorkerDefaultOriginTest,
                         testing::Values(OriginWorkerType::kDedicated,
                                         OriginWorkerType::kShared));

class AdBlockSharedWorkerOriginTest : public AdBlockWorkerOriginTest {};

IN_PROC_BROWSER_TEST_P(AdBlockSharedWorkerOriginTest,
                       LaterClientKeepsCreatorKey) {
  ASSERT_TRUE(content::NavigateToURL(
      web_contents(), https_server_.GetURL("a.com", "/simple.html")));
  auto* opener = web_contents();
  ASSERT_NO_FATAL_FAILURE(
      AddFrame(opener, https_server_.GetURL("b.com", "/simple.html")));
  auto* first = OpenPopup(content::ChildFrameAt(opener, 0), "about:blank");
  ASSERT_NO_FATAL_FAILURE(
      AddFrame(first, https_server_.GetURL("c.com", "/simple.html")));
  auto* first_frame = content::ChildFrameAt(first, 0);
  ASSERT_NO_FATAL_FAILURE(StartWorker(first_frame));
  ASSERT_NO_FATAL_FAILURE(RequestFromWorker(
      first_frame, https_server_.GetURL("c.com", "/simple.html")));

  // Both popups have the B DOM origin and thus the same worker partition.
  // Their recorded Shields keys are A and D respectively.
  ASSERT_TRUE(content::NavigateToURL(
      opener, https_server_.GetURL("d.com", "/simple.html")));
  ASSERT_NO_FATAL_FAILURE(
      AddFrame(opener, https_server_.GetURL("b.com", "/simple.html")));
  auto* second = OpenPopup(content::ChildFrameAt(opener, 0), "about:blank");
  ASSERT_NO_FATAL_FAILURE(
      AddFrame(second, https_server_.GetURL("c.com", "/simple.html")));
  auto* second_frame = content::ChildFrameAt(second, 0);
  ASSERT_NO_FATAL_FAILURE(StartWorker(second_frame));
  EXPECT_EQ(2, EvalJs(second_frame, R"(
    new Promise(resolve => {
      originWorker.port.onmessage = event => resolve(event.data);
      originWorker.port.postMessage('connections');
    })
  )"));
  net::EmbeddedTestServer sockets(net::EmbeddedTestServer::TYPE_HTTPS);
  net::test_server::InstallDefaultWebSocketHandlers(&sockets);
  ASSERT_TRUE(sockets.Start());
  ASSERT_NO_FATAL_FAILURE(RequestFromWorker(
      second_frame,
      net::test_server::GetWebSocketURL(sockets, "/echo-with-no-extension")));
  ExpectWorkerKeys(https_server_.GetURL("a.com", "/"));
}

INSTANTIATE_TEST_SUITE_P(All,
                         AdBlockSharedWorkerOriginTest,
                         testing::Values(OriginWorkerType::kShared));

class AdBlockServiceWorkerPersistenceTest : public AdBlockWorkerOriginTest {
 public:
  void PreRunTestOnMainThread() override {
    PlatformBrowserTest::PreRunTestOnMainThread();
    ASSERT_TRUE(brave_shields::WaitForAdBlockServiceThreads());
    // Restored component preferences refer to the PRE test's temporary files.
    // Install the test component before waiting for its engine to load.
    ASSERT_NO_FATAL_FAILURE(InstallDefaultAdBlockComponent());
  }

 protected:
  enum class StoredKey { kSite, kDefaults, kMissing };

  content::ServiceWorkerContext* service_workers() {
    return profile()->GetDefaultStoragePartition()->GetServiceWorkerContext();
  }

  base::FilePath WorkerRecordPath() {
    return profile()->GetPath().AppendASCII("shields-worker-test-record");
  }

  std::optional<int64_t> StartStoredWorker(const GURL& scope,
                                           const blink::StorageKey& key) {
    base::test::TestFuture<std::optional<int64_t>> started;
    service_workers()->StartWorkerForScope(
        scope, key,
        base::BindLambdaForTesting([&](int64_t version_id,
                                       content::ChildProcessId, int,
                                       const blink::ServiceWorkerToken&) {
          started.SetValue(std::optional<int64_t>(version_id));
        }),
        base::BindLambdaForTesting([&](content::StatusCodeResponse error) {
          ADD_FAILURE() << "Starting the stored worker failed: "
                        << static_cast<int>(error.status_code);
          started.SetValue(std::nullopt);
        }));
    return started.Get();
  }

  void SaveWorkerForRestart(StoredKey stored_key) {
    const GURL script =
        https_server_.GetURL("c.com", "/shields_origin_worker.js");
    GURL expected_key;
    if (stored_key == StoredKey::kDefaults) {
      // A browser registration has no creating document. This exercises an
      // explicit default key without trying to register from an insecure page.
      blink::mojom::ServiceWorkerRegistrationOptions options;
      options.scope = https_server_.GetURL("c.com", "/");
      const auto key =
          blink::StorageKey::CreateFirstParty(url::Origin::Create(script));
      base::test::TestFuture<blink::ServiceWorkerStatusCode> registered;
      service_workers()->RegisterServiceWorker(script, key, options, {},
                                               registered.GetCallback());
      ASSERT_EQ(blink::ServiceWorkerStatusCode::kOk, registered.Get());
      base::test::TestFuture<content::ServiceWorkerCapability> installed;
      service_workers()->CheckHasServiceWorker(options.scope, key,
                                               installed.GetCallback());
      ASSERT_EQ(
          content::ServiceWorkerCapability::SERVICE_WORKER_NO_FETCH_HANDLER,
          installed.Get());
      ASSERT_TRUE(StartStoredWorker(options.scope, key));
    } else {
      client_->omit_worker_context = stored_key == StoredKey::kMissing;
      ASSERT_TRUE(content::NavigateToURL(
          web_contents(), https_server_.GetURL("a.com", "/simple.html")));
      auto* opener = web_contents();
      ASSERT_NO_FATAL_FAILURE(
          AddFrame(opener, https_server_.GetURL("b.com", "/simple.html")));
      auto* popup = OpenPopup(content::ChildFrameAt(opener, 0), "about:blank");
      ASSERT_NO_FATAL_FAILURE(
          AddFrame(popup, https_server_.GetURL("c.com", "/simple.html")));
      auto* frame = content::ChildFrameAt(popup, 0);
      ASSERT_NO_FATAL_FAILURE(StartWorker(frame));
      ASSERT_NO_FATAL_FAILURE(RequestFromWorker(
          frame, https_server_.GetURL("c.com", "/simple.html")));
      if (stored_key == StoredKey::kSite) {
        expected_key = https_server_.GetURL("a.com", "/");
      }
      content::WebContentsDestroyedWatcher destroyed(opener);
      opener->ClosePage();
      destroyed.Wait();
    }

    ASSERT_TRUE(base::test::RunUntil([&] {
      return std::ranges::any_of(
          service_workers()->GetRunningServiceWorkerInfos(),
          [&](const auto& entry) {
            return entry.second.script_url == script &&
                   entry.second.version_status ==
                       content::ServiceWorkerRunningInfo::
                           ServiceWorkerVersionStatus::kActivated;
          });
    }));
    const auto& workers = service_workers()->GetRunningServiceWorkerInfos();
    auto worker = std::ranges::find_if(workers, [&](const auto& entry) {
      return entry.second.script_url == script;
    });
    ASSERT_NE(workers.end(), worker);
    base::Pickle record;
    record.WriteInt64(worker->first);
    record.WriteString(worker->second.scope.spec());
    record.WriteString(worker->second.key.Serialize());
    record.WriteString(expected_key.spec());
    base::ScopedAllowBlockingForTesting allow_blocking;
    ASSERT_TRUE(base::WriteFile(WorkerRecordPath(), record.AsStringView()));
  }

  void CheckWorkerAfterRestart() {
    std::string saved;
    {
      base::ScopedAllowBlockingForTesting allow_blocking;
      ASSERT_TRUE(base::ReadFileToString(WorkerRecordPath(), &saved));
    }
    auto record = base::PickleIterator::WithData(base::as_byte_span(saved));
    int64_t version_id = 0;
    std::string scope;
    std::string serialized_key;
    std::string expected_key;
    ASSERT_TRUE(record.ReadInt64(&version_id));
    ASSERT_TRUE(record.ReadString(&scope));
    ASSERT_TRUE(record.ReadString(&serialized_key));
    ASSERT_TRUE(record.ReadString(&expected_key));
    const auto key = blink::StorageKey::Deserialize(serialized_key);
    ASSERT_TRUE(key);
    const auto started = StartStoredWorker(GURL(scope), *key);
    ASSERT_TRUE(started);
    ASSERT_EQ(version_id, *started);

    // The installed script comes from storage, so the old server's port does
    // not need to be rebound. Observe a real WebSocket and successful fetch
    // from that restored worker through public content APIs.
    net::EmbeddedTestServer sockets(net::EmbeddedTestServer::TYPE_HTTPS);
    net::test_server::ControllableHttpResponse report(&sockets,
                                                      "/worker_origin_report");
    net::test_server::InstallDefaultWebSocketHandlers(&sockets);
    ASSERT_TRUE(sockets.Start());
    base::test::TestFuture<base::Value, const std::optional<std::string>&>
        executed;
    ASSERT_TRUE(service_workers()->ExecuteScriptForTest(
        content::JsReplace(R"(
          run($1).then(connected => fetch($2, {
            method: 'POST', mode: 'no-cors', body: String(connected)
          }));
          true;
        )",
                           net::test_server::GetWebSocketURL(
                               sockets, "/echo-with-no-extension"),
                           sockets.GetURL("/worker_origin_report")),
        version_id, executed.GetCallback()));
    auto [value, error] = executed.Take();
    ASSERT_FALSE(error) << error.value_or("");
    ASSERT_TRUE(value.is_bool());
    ASSERT_TRUE(value.GetBool());
    report.WaitForRequest();
    EXPECT_EQ("true", report.http_request()->content);
    report.Send(net::HTTP_OK, "text/plain", "ok");
    ExpectWorkerKeys(GURL(expected_key));
  }
};

IN_PROC_BROWSER_TEST_P(AdBlockServiceWorkerPersistenceTest,
                       PRE_RestoresCreatorKey) {
  SaveWorkerForRestart(StoredKey::kSite);
}

IN_PROC_BROWSER_TEST_P(AdBlockServiceWorkerPersistenceTest,
                       RestoresCreatorKey) {
  CheckWorkerAfterRestart();
}

IN_PROC_BROWSER_TEST_P(AdBlockServiceWorkerPersistenceTest,
                       PRE_RestoresExplicitDefaults) {
  SaveWorkerForRestart(StoredKey::kDefaults);
}

IN_PROC_BROWSER_TEST_P(AdBlockServiceWorkerPersistenceTest,
                       RestoresExplicitDefaults) {
  CheckWorkerAfterRestart();
}

IN_PROC_BROWSER_TEST_P(AdBlockServiceWorkerPersistenceTest,
                       PRE_OldRegistrationUsesDefaults) {
  SaveWorkerForRestart(StoredKey::kMissing);
}

IN_PROC_BROWSER_TEST_P(AdBlockServiceWorkerPersistenceTest,
                       OldRegistrationUsesDefaults) {
  CheckWorkerAfterRestart();
}

INSTANTIATE_TEST_SUITE_P(All,
                         AdBlockServiceWorkerPersistenceTest,
                         testing::Values(OriginWorkerType::kService));
