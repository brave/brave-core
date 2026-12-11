/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "brave/browser/ephemeral_storage/ephemeral_storage_browsertest.h"

#include <memory>
#include <string_view>

#include "base/memory/raw_ptr.h"
#include "base/path_service.h"
#include "base/strings/escape.h"
#include "base/strings/strcat.h"
#include "base/task/sequenced_task_runner.h"
#include "base/test/metrics/histogram_tester.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/test_future.h"
#include "base/time/time.h"
#include "brave/browser/brave_shields/brave_shields_settings_service_factory.h"
#include "brave/browser/ephemeral_storage/ephemeral_storage_service_factory.h"
#include "brave/browser/ephemeral_storage/ephemeral_storage_tab_helper.h"
#include "brave/components/brave_shields/core/browser/brave_shields_settings_service.h"
#include "brave/components/brave_shields/core/browser/brave_shields_utils.h"
#include "brave/components/brave_shields/core/common/brave_shield_constants.h"
#include "brave/components/brave_shields/core/common/features.h"
#include "brave/components/constants/brave_paths.h"
#include "brave/components/ephemeral_storage/ephemeral_storage_service.h"
#include "chrome/browser/content_settings/cookie_settings_factory.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/history/history_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/content_settings/core/browser/cookie_settings.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/metrics/content/subprocess_metrics_provider.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/browsing_data_remover.h"
#include "content/public/browser/security_principal.h"
#include "content/public/browser/storage_partition.h"
#include "content/public/common/content_paths.h"
#include "content/public/common/content_switches.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/test_navigation_observer.h"
#include "net/base/features.h"
#include "net/dns/mock_host_resolver.h"
#include "net/http/http_status_code.h"
#include "net/test/embedded_test_server/http_response.h"
#include "net/test/embedded_test_server/request_handler_util.h"
#include "services/network/public/cpp/network_switches.h"
#include "third_party/abseil-cpp/absl/strings/str_format.h"
#include "ui/base/mojom/window_open_disposition.mojom.h"

using content::RenderFrameHost;
using content::WebContents;
using HttpRequestMonitor = EphemeralStorageBrowserTest::HttpRequestMonitor;
using net::test_server::BasicHttpResponse;
using net::test_server::EmbeddedTestServer;
using net::test_server::HttpRequest;
using net::test_server::HttpResponse;

namespace {

const char* ToString(EphemeralStorageBrowserTest::StorageType storage_type) {
  switch (storage_type) {
    case EphemeralStorageBrowserTest::StorageType::Session:
      return "session";
    case EphemeralStorageBrowserTest::StorageType::Local:
      return "local";
  }
}

GURL GetHttpRequestURL(const HttpRequest& http_request) {
  return GURL(
      base::StrCat({http_request.base_url.scheme(), "://",
                    http_request.headers.at(net::HttpRequestHeaders::kHost),
                    http_request.relative_url}));
}

std::unique_ptr<HttpResponse> HandleFileRequestWithCustomHeaders(
    HttpRequestMonitor* http_request_monitor,
    const std::vector<base::FilePath>& server_roots,
    const HttpRequest& request) {
  http_request_monitor->OnHttpRequest(request);
  std::unique_ptr<HttpResponse> http_response;
  for (const auto& server_root : server_roots) {
    http_response = net::test_server::HandleFileRequest(server_root, request);
    if (http_response) {
      break;
    }
  }
  if (http_response) {
    GURL request_url = request.GetURL();
    if (request_url.has_query()) {
      if (request_url.query() == "cache") {
        static_cast<BasicHttpResponse*>(http_response.get())
            ->AddCustomHeader("Cache-Control",
                              "public, max-age=604800, immutable");
        static_cast<BasicHttpResponse*>(http_response.get())
            ->AddCustomHeader("Etag", "etag");
      } else {
        std::vector<std::string> cookies =
            base::SplitString(request_url.query(), "&", base::KEEP_WHITESPACE,
                              base::SPLIT_WANT_ALL);
        for (const auto& cookie : cookies) {
          static_cast<BasicHttpResponse*>(http_response.get())
              ->AddCustomHeader("Set-Cookie", cookie);
        }
      }
    }
  }
  return http_response;
}

// This mostly mimics the behavior of /cross-site-with-cookie handler, but with
// additional cookie attributes set.
std::unique_ptr<HttpResponse> HandleCrossSiteRedirectWithSiteCookie(
    EmbeddedTestServer* server,
    const HttpRequest& request) {
  const std::string prefix = "/cross-site-with-site-cookie";
  if (!net::test_server::ShouldHandle(request, prefix)) {
    return nullptr;
  }

  std::string dest_all = base::UnescapeBinaryURLComponent(
      request.relative_url.substr(prefix.size() + 1));

  std::string dest;
  size_t delimiter = dest_all.find("/");
  if (delimiter != std::string::npos) {
    dest = absl::StrFormat("//%s:%hu/%s", dest_all.substr(0, delimiter),
                           server->port(), dest_all.substr(delimiter + 1));
  }

  auto http_response = std::make_unique<BasicHttpResponse>();
  http_response->set_code(net::HTTP_MOVED_PERMANENTLY);
  http_response->AddCustomHeader("Location", dest);
  http_response->AddCustomHeader(
      "Set-Cookie",
      "server-redirect=true;path=/;SameSite=None;Secure;Max-Age=600");
  http_response->set_content_type("text/html");
  http_response->set_content(
      absl::StrFormat("<!doctype html><p>Redirecting to %s", dest));
  return http_response;
}

class BrowsingDataRemoverObserver
    : public content::BrowsingDataRemover::Observer {
 public:
  BrowsingDataRemoverObserver() = default;
  ~BrowsingDataRemoverObserver() override = default;

  void OnBrowsingDataRemoverDone(uint64_t failed_data_types) override {
    run_loop_.Quit();
  }

  void Wait() { run_loop_.Run(); }

 private:
  base::RunLoop run_loop_;
};

}  // namespace

HttpRequestMonitor::HttpRequestMonitor() = default;
HttpRequestMonitor::~HttpRequestMonitor() = default;

void HttpRequestMonitor::OnHttpRequest(const HttpRequest& request) {
  base::AutoLock lock(lock_);
  http_requests_.push_back(request);
}

bool HttpRequestMonitor::HasHttpRequestWithCookie(
    const GURL& url,
    const std::string& cookie_value) const {
  base::AutoLock lock(lock_);
  for (const auto& http_request : http_requests_) {
    if (GetHttpRequestURL(http_request) != url) {
      continue;
    }
    for (const auto& header : http_request.headers) {
      if (header.first == net::HttpRequestHeaders::kCookie &&
          header.second == cookie_value) {
        return true;
      }
    }
  }
  return false;
}

int HttpRequestMonitor::GetHttpRequestsCount(const GURL& url) const {
  base::AutoLock lock(lock_);
  int count = 0;
  for (const auto& http_request : http_requests_) {
    if (GetHttpRequestURL(http_request) == url) {
      ++count;
    }
  }
  return count;
}

void HttpRequestMonitor::Clear() {
  base::AutoLock lock(lock_);
  http_requests_.clear();
}

EphemeralStorageBrowserTest::EphemeralStorageBrowserTest()
    : https_server_(net::EmbeddedTestServer::TYPE_HTTPS) {}

EphemeralStorageBrowserTest::~EphemeralStorageBrowserTest() = default;

void EphemeralStorageBrowserTest::SetUp() {
  ASSERT_TRUE(https_server_.InitializeAndListen());
  InProcessBrowserTest::SetUp();
}

void EphemeralStorageBrowserTest::TearDownOnMainThread() {
  brave_shields_settings_service_ = nullptr;
  InProcessBrowserTest::TearDownOnMainThread();
}

void EphemeralStorageBrowserTest::SetUpOnMainThread() {
  InProcessBrowserTest::SetUpOnMainThread();
  std::vector<base::FilePath> test_data_dirs(2);
  base::PathService::Get(brave::DIR_TEST_DATA, &test_data_dirs[0]);
  base::PathService::Get(content::DIR_TEST_DATA, &test_data_dirs[1]);

  https_server_.RegisterRequestHandler(base::BindRepeating(
      &HandleCrossSiteRedirectWithSiteCookie, &https_server_));
  https_server_.RegisterDefaultHandler(base::BindRepeating(
      &HandleFileRequestWithCustomHeaders,
      base::Unretained(&http_request_monitor_), test_data_dirs));
  https_server_.AddDefaultHandlers(GetChromeTestDataDir());
  content::SetupCrossSiteRedirector(&https_server_);
  https_server_.StartAcceptingConnections();

  mock_cert_verifier_.mock_cert_verifier()->set_default_result(net::OK);

  ASSERT_TRUE(embedded_test_server()->Start());
  host_resolver()->AddRule("*", "127.0.0.1");

  a_site_ephemeral_storage_url_ =
      https_server_.GetURL("a.com", "/ephemeral_storage.html");
  b_site_ephemeral_storage_url_ =
      https_server_.GetURL("b.com", "/ephemeral_storage.html");
  c_site_ephemeral_storage_url_ =
      https_server_.GetURL("c.com", "/ephemeral_storage.html");
  a_site_ephemeral_storage_with_network_cookies_url_ = https_server_.GetURL(
      "a.com", "/ephemeral_storage_with_network_cookies.html");

  brave_shields_settings_service_ =
      BraveShieldsSettingsServiceFactory::GetForProfile(
          browser()->GetProfile());
  ASSERT_TRUE(brave_shields_settings_service_);
}

void EphemeralStorageBrowserTest::SetUpCommandLine(
    base::CommandLine* command_line) {
  InProcessBrowserTest::SetUpCommandLine(command_line);
  mock_cert_verifier_.SetUpCommandLine(command_line);

  // Backgrounded renderer processes run at a lower priority, causing the
  // JS events to slow down. Disable backgrounding so that the tests work
  // properly.
  command_line->AppendSwitch(switches::kDisableRendererBackgrounding);
  command_line->AppendSwitchASCII(
      network::switches::kHostResolverRules,
      absl::StrFormat("MAP *:443 127.0.0.1:%d", https_server_.port()));
}

void EphemeralStorageBrowserTest::SetUpInProcessBrowserTestFixture() {
  InProcessBrowserTest::SetUpInProcessBrowserTestFixture();
  mock_cert_verifier_.SetUpInProcessBrowserTestFixture();
}

void EphemeralStorageBrowserTest::TearDownInProcessBrowserTestFixture() {
  mock_cert_verifier_.TearDownInProcessBrowserTestFixture();
  InProcessBrowserTest::TearDownInProcessBrowserTestFixture();
}

void EphemeralStorageBrowserTest::SetValuesInFrame(RenderFrameHost* frame,
                                                   std::string storage_value,
                                                   std::string cookie_value) {
  SetStorageValueInFrame(frame, storage_value, StorageType::Local);
  SetStorageValueInFrame(frame, storage_value, StorageType::Session);
  SetCookieInFrame(frame, cookie_value);
}

void EphemeralStorageBrowserTest::SetValuesInFrames(WebContents* web_contents,
                                                    std::string storage_value,
                                                    std::string cookie_value) {
  RenderFrameHost* main = web_contents->GetPrimaryMainFrame();
  SetValuesInFrame(main, storage_value, cookie_value);
  SetValuesInFrame(content::ChildFrameAt(main, 0), storage_value, cookie_value);
  SetValuesInFrame(content::ChildFrameAt(main, 1), storage_value, cookie_value);
}

EphemeralStorageBrowserTest::ValuesFromFrame
EphemeralStorageBrowserTest::GetValuesFromFrame(RenderFrameHost* frame) {
  return {
      GetStorageValueInFrame(frame, StorageType::Local),
      GetStorageValueInFrame(frame, StorageType::Session),
      GetCookiesInFrame(frame),
  };
}

EphemeralStorageBrowserTest::ValuesFromFrames
EphemeralStorageBrowserTest::GetValuesFromFrames(WebContents* web_contents) {
  RenderFrameHost* main_frame = web_contents->GetPrimaryMainFrame();
  return {
      GetValuesFromFrame(main_frame),
      GetValuesFromFrame(content::ChildFrameAt(main_frame, 0)),
      GetValuesFromFrame(content::ChildFrameAt(main_frame, 1)),
  };
}

WebContents* EphemeralStorageBrowserTest::LoadURLInNewTab(GURL url) {
  ui_test_utils::AllBrowserTabAddedWaiter add_tab;
  EXPECT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), url, ui::mojom::WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  return add_tab.Wait();
}

void EphemeralStorageBrowserTest::CloseWebContents(WebContents* web_contents) {
  int tab_index =
      browser()->tab_strip_model()->GetIndexOfWebContents(web_contents);

  const int previous_tab_count = browser()->tab_strip_model()->count();
  browser()->tab_strip_model()->CloseWebContentsAt(tab_index,
                                                   TabCloseTypes::CLOSE_NONE);
  EXPECT_EQ(previous_tab_count - 1, browser()->tab_strip_model()->count());
}

void EphemeralStorageBrowserTest::SetStorageValueInFrame(
    RenderFrameHost* host,
    std::string value,
    StorageType storage_type) {
  std::string script = absl::StrFormat(
      "%sStorage.setItem('storage_key', '%s');", ToString(storage_type), value);
  ASSERT_TRUE(content::ExecJs(host, script));
}

content::EvalJsResult EphemeralStorageBrowserTest::GetStorageValueInFrame(
    RenderFrameHost* host,
    StorageType storage_type) {
  std::string script = absl::StrFormat("%sStorage.getItem('storage_key');",
                                       ToString(storage_type));
  return content::EvalJs(host, script);
}

void EphemeralStorageBrowserTest::SetCookieInFrame(RenderFrameHost* host,
                                                   std::string cookie) {
  std::string script = absl::StrFormat(
      "document.cookie='%s; path=/; SameSite=None; Secure'", cookie);
  ASSERT_TRUE(content::ExecJs(host, script));
}

content::EvalJsResult EphemeralStorageBrowserTest::GetCookiesInFrame(
    RenderFrameHost* host) {
  return content::EvalJs(host, "document.cookie");
}

void WaitForCleanup(Profile* profile) {
  // NetworkService closes existing connections when a data removal action
  // linked to these connections is performed. This leads to rare page open
  // failures when the timing is "just right". Do a no-op removal here to make
  // sure the queued Ephemeral Storage cleanup was complete.
  BrowsingDataRemoverObserver data_remover_observer;
  content::BrowsingDataRemover* remover = profile->GetBrowsingDataRemover();
  remover->AddObserver(&data_remover_observer);
  remover->RemoveAndReply(base::Time(), base::Time::Max(), 0, 0,
                          &data_remover_observer);
  data_remover_observer.Wait();
  remover->RemoveObserver(&data_remover_observer);
}

size_t EphemeralStorageBrowserTest::WaitForCleanupAfterKeepAlive(
    Profile* profile) {
  if (!profile) {
    profile = browser()->GetProfile();
  }
  const size_t fired_cnt = EphemeralStorageServiceFactory::GetInstance()
                               ->GetForContext(profile)
                               ->FireCleanupTimersForTesting();
  WaitForCleanup(profile);
  return fired_cnt;
}

void EphemeralStorageBrowserTest::ExpectValuesFromFramesAreEmpty(
    const base::Location& location,
    const ValuesFromFrames& values) {
  testing::ScopedTrace scoped_trace(location.file_name(),
                                    location.line_number(),
                                    "Some values are not empty");

  EXPECT_EQ(base::Value(), values.main_frame.local_storage);
  EXPECT_EQ(base::Value(), values.iframe_1.local_storage);
  EXPECT_EQ(base::Value(), values.iframe_2.local_storage);

  EXPECT_EQ(base::Value(), values.main_frame.session_storage);
  EXPECT_EQ(base::Value(), values.iframe_1.session_storage);
  EXPECT_EQ(base::Value(), values.iframe_2.session_storage);

  EXPECT_EQ("", values.main_frame.cookies);
  EXPECT_EQ("", values.iframe_1.cookies);
  EXPECT_EQ("", values.iframe_2.cookies);
}

void EphemeralStorageBrowserTest::ExpectValuesFromFrameAreEmpty(
    const base::Location& location,
    const ValuesFromFrame& values) {
  testing::ScopedTrace scoped_trace(location.file_name(),
                                    location.line_number(),
                                    "Some values are not empty");

  EXPECT_EQ(base::Value(), values.local_storage);
  EXPECT_EQ(base::Value(), values.session_storage);
  EXPECT_EQ("", values.cookies);
}

void EphemeralStorageBrowserTest::CreateBroadcastChannel(
    RenderFrameHost* frame) {
  EXPECT_TRUE(content::ExecJs(
      frame,
      "self.bc = new BroadcastChannel('channel');"
      "self.bc_message = '';"
      "self.bc.onmessage = (m) => { self.bc_message = m.data; };"
      "if (self.bc.name != 'channel')"
      "  throw new Error('channel name invalid');"));
}

void EphemeralStorageBrowserTest::SendBroadcastMessage(
    RenderFrameHost* frame,
    std::string_view message) {
  EXPECT_TRUE(content::ExecJs(
      frame, content::JsReplace("(async () => {"
                                "  self.bc.postMessage($1);"
                                "  await new Promise(r => setTimeout(r, 200));"
                                "})();",
                                message)));
}

void EphemeralStorageBrowserTest::ClearBroadcastMessage(
    RenderFrameHost* frame) {
  EXPECT_TRUE(content::ExecJs(frame, "self.bc_message = '';"));
}

content::EvalJsResult EphemeralStorageBrowserTest::GetBroadcastMessage(
    RenderFrameHost* frame,
    bool wait_for_non_empty) {
  return content::EvalJs(
      frame, content::JsReplace("(async () => {"
                                "  while ($1 && self.bc_message == '') {"
                                "    await new Promise(r => setTimeout(r, 10));"
                                "  }"
                                "  return self.bc_message;"
                                "})();",
                                wait_for_non_empty));
}

void EphemeralStorageBrowserTest::SetCookieSetting(
    const GURL& url,
    ContentSetting content_setting) {
  auto* host_content_settings_map =
      HostContentSettingsMapFactory::GetForProfile(browser()->GetProfile());
  host_content_settings_map->SetContentSettingCustomScope(
      ContentSettingsPattern::FromString(
          base::StrCat({"[*.]", url.host(), ":*"})),
      ContentSettingsPattern::Wildcard(), ContentSettingsType::COOKIES,
      content_setting);
}

void EphemeralStorageBrowserTest::SetCookieSettingAndFlush(
    const GURL& url,
    ContentSetting content_setting) {
  SetCookieSetting(url, content_setting);
  browser()
      ->GetProfile()
      ->GetDefaultStoragePartition()
      ->FlushNetworkInterfaceForTesting();
}

// Helper to load easy-to-use Indexed DB API.
void EphemeralStorageBrowserTest::LoadIndexedDbHelper(RenderFrameHost* host) {
  static constexpr char kLoadIndexMinScript[] =
      "new Promise((resolve) => {"
      "  const script = document.createElement('script');"
      "  script.onload = () => {"
      "    resolve(true);"
      "  };"
      "  script.onerror = () => {"
      "    resolve(false);"
      "  };"
      "  script.src = '/ephemeral-storage/static/js/libs/index-min.js';"
      "  document.body.appendChild(script);"
      "});";

  ASSERT_EQ(true, content::EvalJs(host, kLoadIndexMinScript));
}

content::EvalJsResult EphemeralStorageBrowserTest::SetIDBValue(
    RenderFrameHost* host) {
  LoadIndexedDbHelper(host);
  return content::EvalJs(host,
                         R"((async () => {
          try {
            await window.idbKeyval.set('a', 'a');
            return true;
          } catch (e) {
            return false;
          }
        })()
      )");
}

HostContentSettingsMap* EphemeralStorageBrowserTest::content_settings() {
  return HostContentSettingsMapFactory::GetForProfile(browser()->GetProfile());
}

network::mojom::CookieManager* EphemeralStorageBrowserTest::CookieManager() {
  return browser()
      ->GetProfile()
      ->GetDefaultStoragePartition()
      ->GetCookieManagerForBrowserProcess();
}

std::vector<net::CanonicalCookie> EphemeralStorageBrowserTest::GetAllCookies() {
  base::test::TestFuture<const std::vector<net::CanonicalCookie>&> future;
  CookieManager()->GetAllCookies(future.GetCallback());
  return future.Take();
}

brave_shields::BraveShieldsSettingsService*
EphemeralStorageBrowserTest::GetBraveShieldsSettingsService() {
  return brave_shields_settings_service_;
}

IN_PROC_BROWSER_TEST_F(EphemeralStorageBrowserTest, StorageIsPartitioned) {
  WebContents* first_party_tab = LoadURLInNewTab(b_site_ephemeral_storage_url_);
  WebContents* site_a_tab1 =
      LoadURLInNewTab(a_site_ephemeral_storage_with_network_cookies_url_);
  WebContents* site_a_tab2 = LoadURLInNewTab(a_site_ephemeral_storage_url_);
  WebContents* site_c_tab = LoadURLInNewTab(c_site_ephemeral_storage_url_);

  EXPECT_EQ(browser()->tab_strip_model()->count(), 5);

  // We set a value in the page where all the frames are first-party.
  SetValuesInFrames(first_party_tab, "b.com - first party", "from=b.com");

  // The page this tab is loaded via a.com and has two b.com third-party
  // iframes. The third-party iframes should have ephemeral storage. That means
  // that their values should be shared by third-party b.com iframes loaded from
  // a.com.
  SetValuesInFrames(site_a_tab1, "a.com", "from=a.com");
  ValuesFromFrames site_a_tab1_values = GetValuesFromFrames(site_a_tab1);
  EXPECT_EQ("a.com", site_a_tab1_values.main_frame.local_storage);
  EXPECT_EQ("a.com", site_a_tab1_values.iframe_1.local_storage);
  EXPECT_EQ("a.com", site_a_tab1_values.iframe_2.local_storage);

  EXPECT_EQ("a.com", site_a_tab1_values.main_frame.session_storage);
  EXPECT_EQ("a.com", site_a_tab1_values.iframe_1.session_storage);
  EXPECT_EQ("a.com", site_a_tab1_values.iframe_2.session_storage);

  EXPECT_EQ("name=acom_simple; from=a.com",
            site_a_tab1_values.main_frame.cookies);
  EXPECT_EQ("name=bcom_simple; from=a.com",
            site_a_tab1_values.iframe_1.cookies);
  EXPECT_EQ("name=bcom_simple; from=a.com",
            site_a_tab1_values.iframe_2.cookies);

  // The second tab is loaded on the same domain, so should see the same
  // storage for the third-party iframes.
  ValuesFromFrames site_a_tab2_values = GetValuesFromFrames(site_a_tab2);
  EXPECT_EQ("a.com", site_a_tab2_values.main_frame.local_storage);
  EXPECT_EQ("a.com", site_a_tab2_values.iframe_1.local_storage);
  EXPECT_EQ("a.com", site_a_tab2_values.iframe_2.local_storage);

  EXPECT_EQ(base::Value(), site_a_tab2_values.main_frame.session_storage);
  EXPECT_EQ(base::Value(), site_a_tab2_values.iframe_1.session_storage);
  EXPECT_EQ(base::Value(), site_a_tab2_values.iframe_2.session_storage);

  EXPECT_EQ("name=acom_simple; from=a.com",
            site_a_tab2_values.main_frame.cookies);
  EXPECT_EQ("name=bcom_simple; from=a.com",
            site_a_tab2_values.iframe_1.cookies);
  EXPECT_EQ("name=bcom_simple; from=a.com",
            site_a_tab2_values.iframe_2.cookies);

  // The storage in the first-party iframes should still reflect the
  // original value that was written in the non-ephemeral storage area.
  ValuesFromFrames first_party_values = GetValuesFromFrames(first_party_tab);
  EXPECT_EQ("b.com - first party", first_party_values.main_frame.local_storage);
  EXPECT_EQ("b.com - first party", first_party_values.iframe_1.local_storage);
  EXPECT_EQ("b.com - first party", first_party_values.iframe_2.local_storage);

  EXPECT_EQ("b.com - first party",
            first_party_values.main_frame.session_storage);
  EXPECT_EQ("b.com - first party", first_party_values.iframe_1.session_storage);
  EXPECT_EQ("b.com - first party", first_party_values.iframe_2.session_storage);

  EXPECT_EQ("from=b.com", first_party_values.main_frame.cookies);
  EXPECT_EQ("from=b.com", first_party_values.iframe_1.cookies);
  EXPECT_EQ("from=b.com", first_party_values.iframe_2.cookies);

  // Even though this page loads b.com iframes as third-party iframes, the TLD
  // differs, so it should get an entirely different ephemeral storage area.
  ValuesFromFrames site_c_tab_values = GetValuesFromFrames(site_c_tab);
  EXPECT_EQ(base::Value(), site_c_tab_values.main_frame.local_storage);
  EXPECT_EQ(base::Value(), site_c_tab_values.iframe_1.local_storage);
  EXPECT_EQ(base::Value(), site_c_tab_values.iframe_2.local_storage);

  EXPECT_EQ(base::Value(), site_c_tab_values.main_frame.session_storage);
  EXPECT_EQ(base::Value(), site_c_tab_values.iframe_1.session_storage);
  EXPECT_EQ(base::Value(), site_c_tab_values.iframe_2.session_storage);

  EXPECT_EQ("", site_c_tab_values.main_frame.cookies);
  EXPECT_EQ("", site_c_tab_values.iframe_1.cookies);
  EXPECT_EQ("", site_c_tab_values.iframe_2.cookies);
}

IN_PROC_BROWSER_TEST_F(EphemeralStorageBrowserTest, LocalStorageIsShared) {
  WebContents* site_a_tab1 =
      LoadURLInNewTab(a_site_ephemeral_storage_with_network_cookies_url_);
  WebContents* site_a_tab2 = LoadURLInNewTab(a_site_ephemeral_storage_url_);

  SetValuesInFrames(site_a_tab1, "a.com", "from=a.com");
  ValuesFromFrames site_a_tab1_values = GetValuesFromFrames(site_a_tab1);
  EXPECT_EQ("a.com", site_a_tab1_values.main_frame.local_storage);
  EXPECT_EQ("a.com", site_a_tab1_values.iframe_1.local_storage);
  EXPECT_EQ("a.com", site_a_tab1_values.iframe_2.local_storage);

  EXPECT_EQ("a.com", site_a_tab1_values.main_frame.session_storage);
  EXPECT_EQ("a.com", site_a_tab1_values.iframe_1.session_storage);
  EXPECT_EQ("a.com", site_a_tab1_values.iframe_2.session_storage);

  EXPECT_EQ("name=acom_simple; from=a.com",
            site_a_tab1_values.main_frame.cookies);
  EXPECT_EQ("name=bcom_simple; from=a.com",
            site_a_tab1_values.iframe_1.cookies);
  EXPECT_EQ("name=bcom_simple; from=a.com",
            site_a_tab1_values.iframe_2.cookies);

  {
    // The second tab is loaded on the same domain, so should see the same
    // storage for the third-party iframes.
    ValuesFromFrames site_a_tab2_values = GetValuesFromFrames(site_a_tab2);
    EXPECT_EQ("a.com", site_a_tab2_values.main_frame.local_storage);
    EXPECT_EQ("a.com", site_a_tab2_values.iframe_1.local_storage);
    EXPECT_EQ("a.com", site_a_tab2_values.iframe_2.local_storage);

    EXPECT_EQ(base::Value(), site_a_tab2_values.main_frame.session_storage);
    EXPECT_EQ(base::Value(), site_a_tab2_values.iframe_1.session_storage);
    EXPECT_EQ(base::Value(), site_a_tab2_values.iframe_2.session_storage);

    EXPECT_EQ("name=acom_simple; from=a.com",
              site_a_tab2_values.main_frame.cookies);
    EXPECT_EQ("name=bcom_simple; from=a.com",
              site_a_tab2_values.iframe_1.cookies);
    EXPECT_EQ("name=bcom_simple; from=a.com",
              site_a_tab2_values.iframe_2.cookies);
  }

  SetValuesInFrames(site_a_tab1, "a.com-modify", "from=a.com-modify");
  {
    ValuesFromFrames site_a_tab2_values = GetValuesFromFrames(site_a_tab2);
    EXPECT_EQ("a.com-modify", site_a_tab2_values.main_frame.local_storage);
    EXPECT_EQ("a.com-modify", site_a_tab2_values.iframe_1.local_storage);
    EXPECT_EQ("a.com-modify", site_a_tab2_values.iframe_2.local_storage);

    EXPECT_EQ(base::Value(), site_a_tab2_values.main_frame.session_storage);
    EXPECT_EQ(base::Value(), site_a_tab2_values.iframe_1.session_storage);
    EXPECT_EQ(base::Value(), site_a_tab2_values.iframe_2.session_storage);

    EXPECT_EQ("name=acom_simple; from=a.com-modify",
              site_a_tab2_values.main_frame.cookies);
    EXPECT_EQ("name=bcom_simple; from=a.com-modify",
              site_a_tab2_values.iframe_1.cookies);
    EXPECT_EQ("name=bcom_simple; from=a.com-modify",
              site_a_tab2_values.iframe_2.cookies);
  }
}

class EphemeralStorageKeepAliveEnabledBrowserTest
    : public EphemeralStorageBrowserTest {
 public:
  EphemeralStorageKeepAliveEnabledBrowserTest() {
    scoped_feature_list_.InitAndEnableFeature(
        net::features::kBraveEphemeralStorageKeepAlive);
  }

 private:
  base::test::ScopedFeatureList scoped_feature_list_;
};

IN_PROC_BROWSER_TEST_F(EphemeralStorageKeepAliveEnabledBrowserTest,
                       NavigatingClearsEphemeralStorageAfterKeepAlive) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), a_site_ephemeral_storage_with_network_cookies_url_));
  auto* web_contents = browser()->tab_strip_model()->GetActiveWebContents();

  SetValuesInFrames(web_contents, "a.com value", "from=a.com");

  ValuesFromFrames values = GetValuesFromFrames(web_contents);
  EXPECT_EQ("a.com value", values.main_frame.local_storage);
  EXPECT_EQ("a.com value", values.iframe_1.local_storage);
  EXPECT_EQ("a.com value", values.iframe_2.local_storage);

  EXPECT_EQ("a.com value", values.main_frame.session_storage);
  EXPECT_EQ("a.com value", values.iframe_1.session_storage);
  EXPECT_EQ("a.com value", values.iframe_2.session_storage);

  EXPECT_EQ("name=acom_simple; from=a.com", values.main_frame.cookies);
  EXPECT_EQ("name=bcom_simple; from=a.com", values.iframe_1.cookies);
  EXPECT_EQ("name=bcom_simple; from=a.com", values.iframe_2.cookies);

  // Navigate away and then navigate back to the original site.
  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(browser(), b_site_ephemeral_storage_url_));
  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(browser(), a_site_ephemeral_storage_url_));

  // within keepalive values should be the same
  ValuesFromFrames before_timeout = GetValuesFromFrames(web_contents);
  EXPECT_EQ("a.com value", before_timeout.main_frame.local_storage);
  EXPECT_EQ("a.com value", before_timeout.iframe_1.local_storage);
  EXPECT_EQ("a.com value", before_timeout.iframe_2.local_storage);

  // Session storage data is stored in a tab until its closed.
  EXPECT_EQ("a.com value", before_timeout.main_frame.session_storage);
  EXPECT_EQ("a.com value", before_timeout.iframe_1.session_storage);
  EXPECT_EQ("a.com value", before_timeout.iframe_2.session_storage);

  EXPECT_EQ("name=acom_simple; from=a.com", before_timeout.main_frame.cookies);
  EXPECT_EQ("name=bcom_simple; from=a.com", before_timeout.iframe_1.cookies);
  EXPECT_EQ("name=bcom_simple; from=a.com", before_timeout.iframe_2.cookies);

  // after keepalive values should be cleared
  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(browser(), b_site_ephemeral_storage_url_));
  EXPECT_TRUE(WaitForCleanupAfterKeepAlive());
  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(browser(), a_site_ephemeral_storage_url_));

  ValuesFromFrames after_timeout = GetValuesFromFrames(web_contents);
  EXPECT_EQ("a.com value", after_timeout.main_frame.local_storage);
  EXPECT_EQ(base::Value(), after_timeout.iframe_1.local_storage);
  EXPECT_EQ(base::Value(), after_timeout.iframe_2.local_storage);

  EXPECT_EQ("a.com value", after_timeout.main_frame.session_storage);
  EXPECT_EQ(base::Value(), after_timeout.iframe_1.session_storage);
  EXPECT_EQ(base::Value(), after_timeout.iframe_2.session_storage);

  EXPECT_EQ("name=acom_simple; from=a.com", after_timeout.main_frame.cookies);
  EXPECT_EQ("", after_timeout.iframe_1.cookies);
  EXPECT_EQ("", after_timeout.iframe_2.cookies);
}

IN_PROC_BROWSER_TEST_F(EphemeralStorageKeepAliveEnabledBrowserTest,
                       ClosingTabClearsEphemeralStorage) {
  WebContents* site_a_tab =
      LoadURLInNewTab(a_site_ephemeral_storage_with_network_cookies_url_);
  EXPECT_EQ(browser()->tab_strip_model()->count(), 2);

  SetValuesInFrames(site_a_tab, "a.com value", "from=a.com");

  ValuesFromFrames values_before = GetValuesFromFrames(site_a_tab);
  EXPECT_EQ("a.com value", values_before.main_frame.local_storage);
  EXPECT_EQ("a.com value", values_before.iframe_1.local_storage);
  EXPECT_EQ("a.com value", values_before.iframe_2.local_storage);

  EXPECT_EQ("a.com value", values_before.main_frame.session_storage);
  EXPECT_EQ("a.com value", values_before.iframe_1.session_storage);
  EXPECT_EQ("a.com value", values_before.iframe_2.session_storage);

  EXPECT_EQ("name=acom_simple; from=a.com", values_before.main_frame.cookies);
  EXPECT_EQ("name=bcom_simple; from=a.com", values_before.iframe_1.cookies);
  EXPECT_EQ("name=bcom_simple; from=a.com", values_before.iframe_2.cookies);

  // Close the new tab which we set ephemeral storage value in. This should
  // clear the ephemeral storage since this is the last tab which has a.com as
  // an eTLD.
  int tab_index =
      browser()->tab_strip_model()->GetIndexOfWebContents(site_a_tab);

  const int previous_tab_count = browser()->tab_strip_model()->count();
  browser()->tab_strip_model()->CloseWebContentsAt(tab_index,
                                                   TabCloseTypes::CLOSE_NONE);
  EXPECT_EQ(previous_tab_count - 1, browser()->tab_strip_model()->count());
  EXPECT_TRUE(WaitForCleanupAfterKeepAlive());

  // Navigate the main tab to the same site.
  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(browser(), a_site_ephemeral_storage_url_));
  auto* web_contents = browser()->tab_strip_model()->GetActiveWebContents();

  // Closing the tab earlier should have cleared the ephemeral storage area.
  ValuesFromFrames values_after = GetValuesFromFrames(web_contents);
  EXPECT_EQ("a.com value", values_after.main_frame.local_storage);
  EXPECT_EQ(base::Value(), values_after.iframe_1.local_storage);
  EXPECT_EQ(base::Value(), values_after.iframe_2.local_storage);

  EXPECT_EQ(base::Value(), values_after.main_frame.session_storage);
  EXPECT_EQ(base::Value(), values_after.iframe_1.session_storage);
  EXPECT_EQ(base::Value(), values_after.iframe_2.session_storage);

  EXPECT_EQ("name=acom_simple; from=a.com", values_after.main_frame.cookies);
  EXPECT_EQ("", values_after.iframe_1.cookies);
  EXPECT_EQ("", values_after.iframe_2.cookies);
}

IN_PROC_BROWSER_TEST_F(EphemeralStorageBrowserTest,
                       ReloadDoesNotClearEphemeralStorage) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), a_site_ephemeral_storage_with_network_cookies_url_));
  auto* web_contents = browser()->tab_strip_model()->GetActiveWebContents();

  SetValuesInFrames(web_contents, "a.com value", "from=a.com");

  ValuesFromFrames values_before = GetValuesFromFrames(web_contents);
  EXPECT_EQ("a.com value", values_before.main_frame.local_storage);
  EXPECT_EQ("a.com value", values_before.iframe_1.local_storage);
  EXPECT_EQ("a.com value", values_before.iframe_2.local_storage);

  EXPECT_EQ("a.com value", values_before.main_frame.session_storage);
  EXPECT_EQ("a.com value", values_before.iframe_1.session_storage);
  EXPECT_EQ("a.com value", values_before.iframe_2.session_storage);

  EXPECT_EQ("name=acom_simple; from=a.com", values_before.main_frame.cookies);
  EXPECT_EQ("name=bcom_simple; from=a.com", values_before.iframe_1.cookies);
  EXPECT_EQ("name=bcom_simple; from=a.com", values_before.iframe_2.cookies);

  // Reload the page (without network cookies).
  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(browser(), a_site_ephemeral_storage_url_));

  ValuesFromFrames values_after = GetValuesFromFrames(web_contents);
  EXPECT_EQ("a.com value", values_after.main_frame.local_storage);
  EXPECT_EQ("a.com value", values_after.iframe_1.local_storage);
  EXPECT_EQ("a.com value", values_after.iframe_2.local_storage);

  EXPECT_EQ("a.com value", values_after.main_frame.session_storage);
  EXPECT_EQ("a.com value", values_after.iframe_1.session_storage);
  EXPECT_EQ("a.com value", values_after.iframe_2.session_storage);

  EXPECT_EQ("name=acom_simple; from=a.com", values_after.main_frame.cookies);
  EXPECT_EQ("name=bcom_simple; from=a.com", values_after.iframe_1.cookies);
  EXPECT_EQ("name=bcom_simple; from=a.com", values_after.iframe_2.cookies);
}

IN_PROC_BROWSER_TEST_F(EphemeralStorageBrowserTest,
                       EphemeralStorageDoesNotLeakBetweenProfiles) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), a_site_ephemeral_storage_with_network_cookies_url_));
  auto* web_contents = browser()->tab_strip_model()->GetActiveWebContents();

  SetValuesInFrames(web_contents, "a.com value", "from=a.com");

  ValuesFromFrames values_before = GetValuesFromFrames(web_contents);
  EXPECT_EQ("a.com value", values_before.main_frame.local_storage);
  EXPECT_EQ("a.com value", values_before.iframe_1.local_storage);
  EXPECT_EQ("a.com value", values_before.iframe_2.local_storage);

  EXPECT_EQ("a.com value", values_before.main_frame.session_storage);
  EXPECT_EQ("a.com value", values_before.iframe_1.session_storage);
  EXPECT_EQ("a.com value", values_before.iframe_2.session_storage);

  EXPECT_EQ("name=acom_simple; from=a.com", values_before.main_frame.cookies);
  EXPECT_EQ("name=bcom_simple; from=a.com", values_before.iframe_1.cookies);
  EXPECT_EQ("name=bcom_simple; from=a.com", values_before.iframe_2.cookies);

  // A browser with the same profile should share all values with the
  // first browser, including ephemeral storage values.
  BrowserWindowInterface* same_profile_browser =
      CreateBrowser(browser()->GetProfile());
  ASSERT_TRUE(ui_test_utils::NavigateToURL(same_profile_browser,
                                           a_site_ephemeral_storage_url_));
  auto* same_profile_web_contents =
      browser()->tab_strip_model()->GetActiveWebContents();

  ValuesFromFrames same_profile_values =
      GetValuesFromFrames(same_profile_web_contents);
  EXPECT_EQ("a.com value", same_profile_values.main_frame.local_storage);
  EXPECT_EQ("a.com value", same_profile_values.iframe_1.local_storage);
  EXPECT_EQ("a.com value", same_profile_values.iframe_2.local_storage);

  EXPECT_EQ("a.com value", same_profile_values.main_frame.session_storage);
  EXPECT_EQ("a.com value", same_profile_values.iframe_1.session_storage);
  EXPECT_EQ("a.com value", same_profile_values.iframe_2.session_storage);

  EXPECT_EQ("name=acom_simple; from=a.com",
            same_profile_values.main_frame.cookies);
  EXPECT_EQ("name=bcom_simple; from=a.com",
            same_profile_values.iframe_1.cookies);
  EXPECT_EQ("name=bcom_simple; from=a.com",
            same_profile_values.iframe_2.cookies);

  // A browser with a different profile shouldn't share any values with
  // the first set of browsers.
  BrowserWindowInterface* private_browser = CreateIncognitoBrowser(nullptr);
  ASSERT_TRUE(ui_test_utils::NavigateToURL(private_browser,
                                           a_site_ephemeral_storage_url_));
  auto* private_web_contents =
      private_browser->tab_strip_model()->GetActiveWebContents();

  ValuesFromFrames private_values = GetValuesFromFrames(private_web_contents);
  EXPECT_EQ(base::Value(), private_values.main_frame.local_storage);
  EXPECT_EQ(base::Value(), private_values.iframe_1.local_storage);
  EXPECT_EQ(base::Value(), private_values.iframe_2.local_storage);

  EXPECT_EQ(base::Value(), private_values.main_frame.session_storage);
  EXPECT_EQ(base::Value(), private_values.iframe_1.session_storage);
  EXPECT_EQ(base::Value(), private_values.iframe_2.session_storage);

  EXPECT_EQ("", private_values.main_frame.cookies);
  EXPECT_EQ("", private_values.iframe_1.cookies);
  EXPECT_EQ("", private_values.iframe_2.cookies);
}

IN_PROC_BROWSER_TEST_F(EphemeralStorageKeepAliveEnabledBrowserTest,
                       NetworkCookiesArePartitioned) {
  GURL a_site_set_cookie_url = https_server_.GetURL(
      "a.com", "/set-cookie?name=acom;path=/;SameSite=None;Secure");
  GURL b_site_set_cookie_url = https_server_.GetURL(
      "b.com", "/set-cookie?name=bcom;path=/;SameSite=None;Secure");

  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), a_site_set_cookie_url));
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), b_site_set_cookie_url));
  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(browser(), a_site_ephemeral_storage_url_));

  std::string a_cookie =
      content::GetCookies(browser()->GetProfile(), GURL("https://a.com/"));
  std::string b_cookie =
      content::GetCookies(browser()->GetProfile(), GURL("https://b.com/"));
  EXPECT_EQ("name=acom", a_cookie);
  EXPECT_EQ("name=bcom", b_cookie);

  // The third-party iframe should not have the b.com cookie that was set on the
  // main frame.
  auto* web_contents = browser()->tab_strip_model()->GetActiveWebContents();
  RenderFrameHost* main_frame = web_contents->GetPrimaryMainFrame();
  RenderFrameHost* iframe_a = content::ChildFrameAt(main_frame, 0);
  RenderFrameHost* iframe_b = content::ChildFrameAt(main_frame, 1);
  ASSERT_EQ("", GetCookiesInFrame(iframe_a));
  ASSERT_EQ("", GetCookiesInFrame(iframe_b));

  // Setting the cookie directly on the third-party iframe should only set the
  // cookie in the ephemeral storage area for that frame.
  GURL b_site_set_ephemeral_cookie_url = https_server_.GetURL(
      "b.com", "/set-cookie?name=bcom_ephemeral;path=/;SameSite=None;Secure");
  NavigateIframeToURL(web_contents, "third_party_iframe_a",
                      b_site_set_ephemeral_cookie_url);
  iframe_a = content::ChildFrameAt(main_frame, 0);
  ASSERT_EQ("name=bcom_ephemeral", GetCookiesInFrame(iframe_a));
  ASSERT_EQ("name=bcom_ephemeral", GetCookiesInFrame(iframe_b));

  // The cookie set in the ephemeral area should not be visible in the main
  // cookie storage.
  b_cookie =
      content::GetCookies(browser()->GetProfile(), GURL("https://b.com/"));
  EXPECT_EQ("name=bcom", b_cookie);

  // Navigating to a new TLD should clear all ephemeral cookies after keep-alive
  // timeout.
  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(browser(), b_site_ephemeral_storage_url_));
  EXPECT_TRUE(WaitForCleanupAfterKeepAlive());
  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(browser(), a_site_ephemeral_storage_url_));

  ValuesFromFrames values_after = GetValuesFromFrames(web_contents);
  EXPECT_EQ("name=acom", values_after.main_frame.cookies);
  EXPECT_EQ("", values_after.iframe_1.cookies);
  EXPECT_EQ("", values_after.iframe_2.cookies);
}

IN_PROC_BROWSER_TEST_F(EphemeralStorageBrowserTest,
                       DocumentCookieSwitchesBackendWhenCookieSettingChanges) {
  GURL b_site_set_cookie_url = https_server_.GetURL(
      "b.com", "/set-cookie?name=bcom;path=/;SameSite=None;Secure");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), b_site_set_cookie_url));
  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(browser(), a_site_ephemeral_storage_url_));

  auto* web_contents = browser()->tab_strip_model()->GetActiveWebContents();
  RenderFrameHost* main_frame = web_contents->GetPrimaryMainFrame();
  RenderFrameHost* iframe_b = content::ChildFrameAt(main_frame, 1);

  // Third-party iframe uses ephemeral storage; the persistent b.com cookie is
  // hidden. Prime the renderer cache with the ephemeral value.
  ASSERT_EQ("", GetCookiesInFrame(iframe_b));
  SetCookieInFrame(iframe_b, "name=bcom_ephemeral");
  ASSERT_EQ("name=bcom_ephemeral", GetCookiesInFrame(iframe_b));

  brave_shields::SetCookieControlType(
      content_settings(), browser()->GetProfile()->GetPrefs(),
      brave_shields::ControlType::ALLOW, a_site_ephemeral_storage_url_);
  browser()
      ->GetProfile()
      ->GetDefaultStoragePartition()
      ->FlushNetworkInterfaceForTesting();

  EXPECT_EQ("name=bcom", GetCookiesInFrame(iframe_b));
}

IN_PROC_BROWSER_TEST_F(EphemeralStorageBrowserTest,
                       DocumentCookieWarmCacheSwitchesToEphemeralBackend) {
  GURL b_site_set_cookie_url = https_server_.GetURL(
      "b.com", "/set-cookie?name=bcom;path=/;SameSite=None;Secure");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), b_site_set_cookie_url));
  auto* storage_partition =
      browser()->GetProfile()->GetDefaultStoragePartition();
  brave_shields::SetCookieControlType(
      content_settings(), browser()->GetProfile()->GetPrefs(),
      brave_shields::ControlType::ALLOW, a_site_ephemeral_storage_url_);
  storage_partition->FlushNetworkInterfaceForTesting();
  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(browser(), a_site_ephemeral_storage_url_));

  auto* web_contents = browser()->tab_strip_model()->GetActiveWebContents();
  RenderFrameHost* iframe_b =
      content::ChildFrameAt(web_contents->GetPrimaryMainFrame(), 1);

  // Persistent storage: the second read is served from the renderer cache.
  ASSERT_EQ("name=bcom", GetCookiesInFrame(iframe_b));
  base::HistogramTester histogram_tester;
  ASSERT_EQ("name=bcom", GetCookiesInFrame(iframe_b));
  content::FetchHistogramsFromChildProcesses();
  metrics::SubprocessMetricsProvider::MergeHistogramDeltasForTesting();
  ASSERT_EQ(1, histogram_tester.GetBucketCount(
                   "Blink.Experimental.Cookies.IpcNeeded", false));

  brave_shields::SetCookieControlType(
      content_settings(), browser()->GetProfile()->GetPrefs(),
      brave_shields::ControlType::BLOCK_THIRD_PARTY,
      a_site_ephemeral_storage_url_);
  storage_partition->FlushNetworkInterfaceForTesting();

  // Cookie-settings changes must bump the shared version so the cached
  // persistent value is not returned from the now-ephemeral context.
  EXPECT_EQ("", GetCookiesInFrame(iframe_b));
}

IN_PROC_BROWSER_TEST_F(EphemeralStorageBrowserTest,
                       DocumentCookieReadTakesSharedMemoryFastPath) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), https_server_.GetURL("a.com", "/simple.html")));
  auto* web_contents = browser()->tab_strip_model()->GetActiveWebContents();
  RenderFrameHost* main_frame = web_contents->GetPrimaryMainFrame();

  // First read populates the renderer cache and shared-memory client.
  EXPECT_EQ("", GetCookiesInFrame(main_frame));

  base::HistogramTester histogram_tester;
  EXPECT_EQ("", GetCookiesInFrame(main_frame));
  EXPECT_EQ("", GetCookiesInFrame(main_frame));
  content::FetchHistogramsFromChildProcesses();
  metrics::SubprocessMetricsProvider::MergeHistogramDeltasForTesting();
  EXPECT_GE(histogram_tester.GetBucketCount(
                "Blink.Experimental.Cookies.IpcNeeded", false),
            1);
}

IN_PROC_BROWSER_TEST_F(EphemeralStorageBrowserTest,
                       DocumentCookieInEphemeralFrameSeesNetworkSetCookie) {
  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(browser(), a_site_ephemeral_storage_url_));
  auto* web_contents = browser()->tab_strip_model()->GetActiveWebContents();
  RenderFrameHost* iframe_b =
      content::ChildFrameAt(web_contents->GetPrimaryMainFrame(), 1);

  // Prime the renderer cache.
  ASSERT_EQ("", GetCookiesInFrame(iframe_b));
  ASSERT_EQ("", GetCookiesInFrame(iframe_b));

  ASSERT_TRUE(content::ExecJs(
      iframe_b,
      "fetch('/set-cookie?net=1;SameSite=None;Secure').then(r => r.text())"));
  EXPECT_EQ("net=1", GetCookiesInFrame(iframe_b));
}

IN_PROC_BROWSER_TEST_F(EphemeralStorageBrowserTest,
                       CookieStoreChangeEventsDoNotCrossEphemeralPartitions) {
  WebContents* b_tab =
      LoadURLInNewTab(https_server_.GetURL("b.com", "/simple.html"));
  ASSERT_TRUE(content::ExecJs(b_tab, R"(
      window.cookieChanges = [];
      cookieStore.addEventListener('change', e => {
        for (const c of e.changed) {
          window.cookieChanges.push(c.name + '=' + c.value);
        }
      });
  )"));

  WebContents* a_tab = LoadURLInNewTab(a_site_ephemeral_storage_url_);
  RenderFrameHost* iframe_b =
      content::ChildFrameAt(a_tab->GetPrimaryMainFrame(), 1);
  SetCookieInFrame(iframe_b, "leak=ephemeral");
  ASSERT_EQ("leak=ephemeral", GetCookiesInFrame(iframe_b));

  // A first-party write is delivered after any event queued by
  // SetCookieInFrame(iframe_b, "leak=ephemeral"), so it is the only change the
  // b.com tab may observe.
  EXPECT_EQ(base::Value(base::ListValue().Append("own=persistent")),
            content::EvalJs(b_tab, R"(
      new Promise(resolve => {
        cookieStore.addEventListener('change', e => {
          if (e.changed.some(c => c.name === 'own')) {
            resolve(window.cookieChanges);
          }
        });
        cookieStore.set({name: 'own', value: 'persistent', sameSite: 'none'});
      });
  )"));
}

// A third-party frame using ephemeral storage must not observe cookieStore
// change events for the site's real first-party cookies, which live in the
// main (persistent) jar. Otherwise an embedded tracker could learn the user's
// first-party identifier while a first-party tab on the tracker's site is open.
IN_PROC_BROWSER_TEST_F(EphemeralStorageBrowserTest,
                       CookieStoreChangeEventsDoNotLeakFirstPartyToThirdParty) {
  // b.com embedded as a third-party frame under a.com uses ephemeral storage.
  WebContents* a_tab = LoadURLInNewTab(a_site_ephemeral_storage_url_);
  RenderFrameHost* iframe_b =
      content::ChildFrameAt(a_tab->GetPrimaryMainFrame(), 1);

  // Record every cookieStore change the third-party ephemeral frame observes.
  ASSERT_TRUE(content::ExecJs(iframe_b, R"(
      window.cookieChanges = [];
      cookieStore.addEventListener('change', e => {
        for (const c of e.changed) {
          window.cookieChanges.push(c.name + '=' + c.value);
        }
      });
  )"));

  // b.com as a first-party tab writes a cookie into the main (persistent) jar.
  // Wait until that tab observes it, so the change has fully propagated.
  WebContents* b_first_party_tab =
      LoadURLInNewTab(https_server_.GetURL("b.com", "/simple.html"));
  ASSERT_TRUE(content::ExecJs(b_first_party_tab, R"(
      new Promise(resolve => {
        cookieStore.addEventListener('change', e => {
          if (e.changed.some(c => c.name === 'id')) {
            resolve();
          }
        });
        cookieStore.set({name: 'id', value: 'secret', sameSite: 'none'});
      });
  )"));

  // A sentinel write inside the third-party frame's own ephemeral jar is
  // delivered after any event that leaked from the first-party 'id' cookie
  // write in b_first_party_tab, because change events are ordered on the
  // frame's listener. So it is the only change the frame may observe: the
  // first-party 'id' cookie must not appear.
  EXPECT_EQ(base::Value(base::ListValue().Append("sentinel=ephemeral")),
            content::EvalJs(iframe_b, R"(
      new Promise(resolve => {
        cookieStore.addEventListener('change', e => {
          if (e.changed.some(c => c.name === 'sentinel')) {
            resolve(window.cookieChanges);
          }
        });
        cookieStore.set(
            {name: 'sentinel', value: 'ephemeral', sameSite: 'none'});
      });
  )"));
}

IN_PROC_BROWSER_TEST_F(EphemeralStorageBrowserTest, NetworkCookiesAreSentIn3p) {
  WebContents* site_a_tab = LoadURLInNewTab(a_site_ephemeral_storage_url_);
  SetValuesInFrames(site_a_tab, "a.com", "from=a.com");

  WebContents* site_a_tab2 = LoadURLInNewTab(a_site_ephemeral_storage_url_);

  // Non 3p request should have cookies in headers.
  EXPECT_TRUE(http_request_monitor_.HasHttpRequestWithCookie(
      a_site_ephemeral_storage_url_, "from=a.com"));
  // 3p requests should have cookies in headers from the ephemeral
  // storage.
  EXPECT_TRUE(http_request_monitor_.HasHttpRequestWithCookie(
      b_site_ephemeral_storage_url_, "from=a.com"));
  EXPECT_TRUE(http_request_monitor_.HasHttpRequestWithCookie(
      b_site_ephemeral_storage_url_.Resolve("/simple.html"), "from=a.com"));

  // Cookie values should be available via JS API.
  ValuesFromFrames site_a_tab2_values = GetValuesFromFrames(site_a_tab2);
  EXPECT_EQ("a.com", site_a_tab2_values.main_frame.local_storage);
  EXPECT_EQ("a.com", site_a_tab2_values.iframe_1.local_storage);
  EXPECT_EQ("a.com", site_a_tab2_values.iframe_2.local_storage);

  EXPECT_EQ(base::Value(), site_a_tab2_values.main_frame.session_storage);
  EXPECT_EQ(base::Value(), site_a_tab2_values.iframe_1.session_storage);
  EXPECT_EQ(base::Value(), site_a_tab2_values.iframe_2.session_storage);

  EXPECT_EQ("from=a.com", site_a_tab2_values.main_frame.cookies);
  EXPECT_EQ("from=a.com", site_a_tab2_values.iframe_1.cookies);
  EXPECT_EQ("from=a.com", site_a_tab2_values.iframe_2.cookies);
}

IN_PROC_BROWSER_TEST_F(EphemeralStorageBrowserTest, NetworkCookiesAreSetIn3p) {
  WebContents* site_a_tab =
      LoadURLInNewTab(a_site_ephemeral_storage_with_network_cookies_url_);

  ValuesFromFrames site_a_tab_values = GetValuesFromFrames(site_a_tab);
  EXPECT_EQ(base::Value(), site_a_tab_values.main_frame.local_storage);
  EXPECT_EQ(base::Value(), site_a_tab_values.iframe_1.local_storage);
  EXPECT_EQ(base::Value(), site_a_tab_values.iframe_2.local_storage);

  EXPECT_EQ(base::Value(), site_a_tab_values.main_frame.session_storage);
  EXPECT_EQ(base::Value(), site_a_tab_values.iframe_1.session_storage);
  EXPECT_EQ(base::Value(), site_a_tab_values.iframe_2.session_storage);

  EXPECT_EQ("name=acom_simple", site_a_tab_values.main_frame.cookies);
  EXPECT_EQ("name=bcom_simple", site_a_tab_values.iframe_1.cookies);
  EXPECT_EQ("name=bcom_simple", site_a_tab_values.iframe_2.cookies);

  WebContents* site_a_tab2 = LoadURLInNewTab(a_site_ephemeral_storage_url_);

  // Cookie values should be available via JS API.
  ValuesFromFrames site_a_tab2_values = GetValuesFromFrames(site_a_tab2);
  EXPECT_EQ(base::Value(), site_a_tab2_values.main_frame.local_storage);
  EXPECT_EQ(base::Value(), site_a_tab2_values.iframe_1.local_storage);
  EXPECT_EQ(base::Value(), site_a_tab2_values.iframe_2.local_storage);

  EXPECT_EQ(base::Value(), site_a_tab2_values.main_frame.session_storage);
  EXPECT_EQ(base::Value(), site_a_tab2_values.iframe_1.session_storage);
  EXPECT_EQ(base::Value(), site_a_tab2_values.iframe_2.session_storage);

  EXPECT_EQ("name=acom_simple", site_a_tab2_values.main_frame.cookies);
  EXPECT_EQ("name=bcom_simple", site_a_tab2_values.iframe_1.cookies);
  EXPECT_EQ("name=bcom_simple", site_a_tab2_values.iframe_2.cookies);

  WebContents* site_b_tab = LoadURLInNewTab(b_site_ephemeral_storage_url_);

  // On another 1p site, ephemeral cookies should be empty.
  ValuesFromFrames site_b_tab_values = GetValuesFromFrames(site_b_tab);
  EXPECT_EQ(base::Value(), site_b_tab_values.main_frame.local_storage);
  EXPECT_EQ(base::Value(), site_b_tab_values.iframe_1.local_storage);
  EXPECT_EQ(base::Value(), site_b_tab_values.iframe_2.local_storage);

  EXPECT_EQ(base::Value(), site_b_tab_values.main_frame.session_storage);
  EXPECT_EQ(base::Value(), site_b_tab_values.iframe_1.session_storage);
  EXPECT_EQ(base::Value(), site_b_tab_values.iframe_2.session_storage);

  EXPECT_EQ("", site_b_tab_values.main_frame.cookies);
  EXPECT_EQ("", site_b_tab_values.iframe_1.cookies);
  EXPECT_EQ("", site_b_tab_values.iframe_2.cookies);
}

IN_PROC_BROWSER_TEST_F(EphemeralStorageBrowserTest,
                       BroadcastChannelIsPartitioned) {
  // Create tabs.
  WebContents* site_a_tab1 = LoadURLInNewTab(a_site_ephemeral_storage_url_);
  WebContents* site_a_tab2 = LoadURLInNewTab(a_site_ephemeral_storage_url_);
  WebContents* site_b_tab1 = LoadURLInNewTab(b_site_ephemeral_storage_url_);
  WebContents* site_b_tab2 = LoadURLInNewTab(b_site_ephemeral_storage_url_);

  // Gather all WebContents and frames in a usable structure.
  base::flat_map<WebContents*, std::vector<RenderFrameHost*>> frames;
  for (auto* wc : {site_a_tab1, site_a_tab2, site_b_tab1, site_b_tab2}) {
    auto* main_rfh = wc->GetPrimaryMainFrame();
    CreateBroadcastChannel(main_rfh);
    frames[wc].push_back(main_rfh);
    for (size_t child_idx = 0; child_idx < 4; ++child_idx) {
      auto* child_rfh = content::ChildFrameAt(main_rfh, child_idx);
      CreateBroadcastChannel(child_rfh);
      frames[wc].push_back(child_rfh);
    }
  }

  // Prepare test cases.
  struct TestCase {
    raw_ptr<RenderFrameHost> send = nullptr;
    std::vector<raw_ptr<RenderFrameHost>> expect_received;
  } const kTestCases[] = {
      {// Send from a.com main frame.
       .send = frames[site_a_tab1][0],
       // Expect received in both a.com tabs and nested 1p a.com frames.
       .expect_received = {frames[site_a_tab1][3], frames[site_a_tab2][0],
                           frames[site_a_tab2][3]}},
      {// Send from 3p b.com frame.
       .send = frames[site_a_tab1][1],
       // Expect received in 3p b.com frames inside a.com.
       .expect_received = {frames[site_a_tab1][2], frames[site_a_tab1][4],
                           frames[site_a_tab2][1], frames[site_a_tab2][2],
                           frames[site_a_tab2][4]}},
      {// Send from 3p a.com frame.
       .send = frames[site_b_tab1][3],
       // Expect received in 3p a.com frame inside b.com.
       .expect_received = {frames[site_b_tab2][3]}},
      {// Send from b.com main frame.
       .send = frames[site_b_tab1][0],
       // Expect received in both b.com tabs and nested 1p b.com frames.
       .expect_received = {frames[site_b_tab1][1], frames[site_b_tab1][2],
                           frames[site_b_tab1][4], frames[site_b_tab2][0],
                           frames[site_b_tab2][1], frames[site_b_tab2][2],
                           frames[site_b_tab2][4]}},
  };

  static constexpr char kTestMessage[] = "msg";
  for (const auto& test_case : kTestCases) {
    // RenderFrameHosts that were expected to sent something or receive
    // something. The set is used to skip RFHs in "expect received nothing"
    // phase.
    base::flat_set<RenderFrameHost*> processed_rfhs;

    // Send broadcast message.
    SendBroadcastMessage(test_case.send, kTestMessage);
    processed_rfhs.insert(test_case.send);

    // Expect broadcast message is received in these frames.
    for (RenderFrameHost* rfh : test_case.expect_received) {
      SCOPED_TRACE(testing::Message()
                   << "WebContents URL: "
                   << content::WebContents::FromRenderFrameHost(rfh)
                          ->GetLastCommittedURL()
                   << " RFH URL: " << rfh->GetLastCommittedURL());
      EXPECT_EQ(kTestMessage, GetBroadcastMessage(rfh, true));
      processed_rfhs.insert(rfh);
    }

    for (const auto& wc_frames : frames) {
      for (auto* rfh : wc_frames.second) {
        if (!processed_rfhs.contains(rfh)) {
          SCOPED_TRACE(testing::Message()
                       << "WebContents URL: "
                       << wc_frames.first->GetLastCommittedURL()
                       << " RFH URL: " << rfh->GetLastCommittedURL());
          EXPECT_NE(kTestMessage, GetBroadcastMessage(rfh, false));
        }
        ClearBroadcastMessage(rfh);
      }
    }
  }
}

IN_PROC_BROWSER_TEST_F(EphemeralStorageBrowserTest,
                       FirstPartyNestedInThirdParty) {
  auto* web_contents = browser()->tab_strip_model()->GetActiveWebContents();

  GURL a_site_set_cookie_url = https_server_.GetURL(
      "a.com", "/set-cookie?name=acom;path=/;SameSite=None;Secure");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), a_site_set_cookie_url));
  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(browser(), a_site_ephemeral_storage_url_));

  RenderFrameHost* site_a_main_frame = web_contents->GetPrimaryMainFrame();
  RenderFrameHost* third_party_nested_bcom_frames =
      content::ChildFrameAt(site_a_main_frame, 3);
  ASSERT_NE(third_party_nested_bcom_frames, nullptr);
  RenderFrameHost* third_party_nested_bcom_nested_acom =
      content::ChildFrameAt(third_party_nested_bcom_frames, 2);
  ASSERT_NE(third_party_nested_bcom_nested_acom, nullptr);

  WebContents* site_b_tab = LoadURLInNewTab(b_site_ephemeral_storage_url_);
  RenderFrameHost* site_b_main_frame = site_b_tab->GetPrimaryMainFrame();
  RenderFrameHost* third_party_nested_acom =
      content::ChildFrameAt(site_b_main_frame, 2);
  ASSERT_NE(third_party_nested_acom, nullptr);

  ASSERT_EQ("name=acom", GetCookiesInFrame(site_a_main_frame));
  ASSERT_EQ("name=acom",
            GetCookiesInFrame(third_party_nested_bcom_nested_acom));
  ASSERT_EQ("", GetCookiesInFrame(third_party_nested_acom));

  SetValuesInFrame(site_a_main_frame, "first-party-a.com",
                   "name=first-party-a.com");
  SetValuesInFrame(third_party_nested_acom, "third-party-a.com",
                   "name=third-party-a.com");

  // Values in a.com (main) -> b.com -> a.com frame.
  ValuesFromFrame cross_site_acom_values =
      GetValuesFromFrame(third_party_nested_bcom_nested_acom);
  // a.com -> b.com -> a.com is considered third-party. Storage should be
  // partitioned from the main frame.
  EXPECT_EQ(base::Value(), cross_site_acom_values.local_storage);
  EXPECT_EQ(base::Value(), cross_site_acom_values.session_storage);
  // Cookies are not partitioned via kThirdPartyStoragePartitioning feature.
  EXPECT_EQ("name=first-party-a.com", cross_site_acom_values.cookies);

  ValuesFromFrame third_party_values =
      GetValuesFromFrame(third_party_nested_acom);
  EXPECT_EQ("third-party-a.com", third_party_values.local_storage);
  EXPECT_EQ("third-party-a.com", third_party_values.session_storage);
  EXPECT_EQ("name=third-party-a.com", third_party_values.cookies);
}

IN_PROC_BROWSER_TEST_F(EphemeralStorageBrowserTest,
                       CookiesPartitionedBetweenLocalhostAndLoopbackIp) {
  const GURL localhost_page = https_server_.GetURL("localhost", "/simple.html");
  const GURL loopback_page = https_server_.GetURL("127.0.0.1", "/simple.html");
  const GURL loopback_set_cookie_url = https_server_.GetURL(
      "127.0.0.1",
      "/set-cookie?name=loopback_ephemeral;path=/;SameSite=None;Secure");

  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), localhost_page));
  auto* web_contents = browser()->tab_strip_model()->GetActiveWebContents();

  ASSERT_TRUE(content::ExecJs(web_contents, content::JsReplace(R"(
        new Promise((resolve) => {
          const frame = document.createElement('iframe');
          frame.id = 'loopback_iframe';
          frame.onload = () => resolve(true);
          frame.src = $1;
          document.body.appendChild(frame);
        });
      )",
                                                               loopback_page)));

  RenderFrameHost* main_frame = web_contents->GetPrimaryMainFrame();
  RenderFrameHost* loopback_iframe = content::ChildFrameAt(main_frame, 0);
  ASSERT_TRUE(loopback_iframe);

  SetCookieInFrame(loopback_iframe, "name=loopback_ephemeral");
  EXPECT_EQ("name=loopback_ephemeral", GetCookiesInFrame(loopback_iframe));

  // Ephemeral 3p cookies must not land in the persistent jar.
  EXPECT_EQ("", content::GetCookies(browser()->GetProfile(), loopback_page));

  // Opening the loopback origin top-level must not see the 3p cookie.
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), loopback_page));
  EXPECT_EQ("", GetCookiesInFrame(browser()
                                      ->tab_strip_model()
                                      ->GetActiveWebContents()
                                      ->GetPrimaryMainFrame()));
  EXPECT_EQ("", content::GetCookies(browser()->GetProfile(), loopback_page));

  // Setting via a third-party navigation under localhost is also ephemeral.
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), localhost_page));
  web_contents = browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(content::ExecJs(web_contents,
                              content::JsReplace(R"(
        new Promise((resolve) => {
          const frame = document.createElement('iframe');
          frame.id = 'loopback_iframe';
          frame.onload = () => resolve(true);
          frame.src = $1;
          document.body.appendChild(frame);
        });
      )",
                                                 loopback_set_cookie_url)));
  EXPECT_EQ("", content::GetCookies(browser()->GetProfile(), loopback_page));
}

class EphemeralStorageKeepAliveDisabledBrowserTest
    : public EphemeralStorageBrowserTest {
 public:
  EphemeralStorageKeepAliveDisabledBrowserTest() {
    scoped_feature_list_.InitAndDisableFeature(
        net::features::kBraveEphemeralStorageKeepAlive);
  }

 private:
  base::test::ScopedFeatureList scoped_feature_list_;
};

IN_PROC_BROWSER_TEST_F(EphemeralStorageKeepAliveDisabledBrowserTest,
                       NavigatingClearsEphemeralStorageWhenKeepAliveDisabled) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), a_site_ephemeral_storage_with_network_cookies_url_));
  auto* web_contents = browser()->tab_strip_model()->GetActiveWebContents();

  SetValuesInFrames(web_contents, "a.com value", "from=a.com");

  ValuesFromFrames values_before = GetValuesFromFrames(web_contents);
  EXPECT_EQ("a.com value", values_before.main_frame.local_storage);
  EXPECT_EQ("a.com value", values_before.iframe_1.local_storage);
  EXPECT_EQ("a.com value", values_before.iframe_2.local_storage);

  EXPECT_EQ("a.com value", values_before.main_frame.session_storage);
  EXPECT_EQ("a.com value", values_before.iframe_1.session_storage);
  EXPECT_EQ("a.com value", values_before.iframe_2.session_storage);

  EXPECT_EQ("name=acom_simple; from=a.com", values_before.main_frame.cookies);
  EXPECT_EQ("name=bcom_simple; from=a.com", values_before.iframe_1.cookies);
  EXPECT_EQ("name=bcom_simple; from=a.com", values_before.iframe_2.cookies);

  // Navigate away and then navigate back to the original site.
  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(browser(), b_site_ephemeral_storage_url_));
  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(browser(), a_site_ephemeral_storage_url_));

  ValuesFromFrames values_after = GetValuesFromFrames(web_contents);
  EXPECT_EQ("a.com value", values_after.main_frame.local_storage);
  EXPECT_EQ(base::Value(), values_after.iframe_1.local_storage);
  EXPECT_EQ(base::Value(), values_after.iframe_2.local_storage);

  EXPECT_EQ("a.com value", values_after.main_frame.session_storage);
  EXPECT_EQ(base::Value(), values_after.iframe_1.session_storage);
  EXPECT_EQ(base::Value(), values_after.iframe_2.session_storage);

  EXPECT_EQ("name=acom_simple; from=a.com", values_after.main_frame.cookies);
  EXPECT_EQ("", values_after.iframe_1.cookies);
  EXPECT_EQ("", values_after.iframe_2.cookies);
}

IN_PROC_BROWSER_TEST_F(EphemeralStorageKeepAliveDisabledBrowserTest,
                       ClosingTabClearsEphemeralStorage) {
  WebContents* site_a_tab =
      LoadURLInNewTab(a_site_ephemeral_storage_with_network_cookies_url_);
  EXPECT_EQ(browser()->tab_strip_model()->count(), 2);

  SetValuesInFrames(site_a_tab, "a.com value", "from=a.com");

  ValuesFromFrames values_before = GetValuesFromFrames(site_a_tab);
  EXPECT_EQ("a.com value", values_before.main_frame.local_storage);
  EXPECT_EQ("a.com value", values_before.iframe_1.local_storage);
  EXPECT_EQ("a.com value", values_before.iframe_2.local_storage);

  EXPECT_EQ("a.com value", values_before.main_frame.session_storage);
  EXPECT_EQ("a.com value", values_before.iframe_1.session_storage);
  EXPECT_EQ("a.com value", values_before.iframe_2.session_storage);

  EXPECT_EQ("name=acom_simple; from=a.com", values_before.main_frame.cookies);
  EXPECT_EQ("name=bcom_simple; from=a.com", values_before.iframe_1.cookies);
  EXPECT_EQ("name=bcom_simple; from=a.com", values_before.iframe_2.cookies);

  // Close the new tab which we set ephemeral storage value in. This should
  // clear the ephemeral storage since this is the last tab which has a.com as
  // an eTLD.
  int tab_index =
      browser()->tab_strip_model()->GetIndexOfWebContents(site_a_tab);
  const int previous_tab_count = browser()->tab_strip_model()->count();
  browser()->tab_strip_model()->CloseWebContentsAt(tab_index,
                                                   TabCloseTypes::CLOSE_NONE);
  EXPECT_EQ(previous_tab_count - 1, browser()->tab_strip_model()->count());

  // Navigate the main tab to the same site.
  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(browser(), a_site_ephemeral_storage_url_));
  auto* web_contents = browser()->tab_strip_model()->GetActiveWebContents();

  // Closing the tab earlier should have cleared the ephemeral storage area.
  ValuesFromFrames values_after = GetValuesFromFrames(web_contents);
  EXPECT_EQ("a.com value", values_after.main_frame.local_storage);
  EXPECT_EQ(base::Value(), values_after.iframe_1.local_storage);
  EXPECT_EQ(base::Value(), values_after.iframe_2.local_storage);

  EXPECT_EQ(base::Value(), values_after.main_frame.session_storage);
  EXPECT_EQ(base::Value(), values_after.iframe_1.session_storage);
  EXPECT_EQ(base::Value(), values_after.iframe_2.session_storage);

  EXPECT_EQ("name=acom_simple; from=a.com", values_after.main_frame.cookies);
  EXPECT_EQ("", values_after.iframe_1.cookies);
  EXPECT_EQ("", values_after.iframe_2.cookies);
}

class EphemeralStorageNoSiteIsolationAndKeepAliveDisabledBrowserTest
    : public EphemeralStorageKeepAliveDisabledBrowserTest {
 public:
  EphemeralStorageNoSiteIsolationAndKeepAliveDisabledBrowserTest() = default;

  void SetUpCommandLine(base::CommandLine* command_line) override {
    EphemeralStorageKeepAliveDisabledBrowserTest::SetUpCommandLine(
        command_line);
    command_line->AppendSwitch(switches::kDisableSiteIsolation);
  }
};

// Test for Android-specific bug when a renderer reuses CachedStorageArea in the
// same process without a proper cleanup.
IN_PROC_BROWSER_TEST_F(
    EphemeralStorageNoSiteIsolationAndKeepAliveDisabledBrowserTest,
    RenderInitiatedNavigationClearsEphemeralStorage) {
  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(browser(), a_site_ephemeral_storage_url_));
  auto* web_contents = browser()->tab_strip_model()->GetActiveWebContents();

  SetValuesInFrames(web_contents, "a.com value", "from=a.com");

  ValuesFromFrames values_before = GetValuesFromFrames(web_contents);
  EXPECT_EQ("a.com value", values_before.main_frame.local_storage);
  EXPECT_EQ("a.com value", values_before.iframe_1.local_storage);
  EXPECT_EQ("a.com value", values_before.iframe_2.local_storage);

  EXPECT_EQ("a.com value", values_before.main_frame.session_storage);
  EXPECT_EQ("a.com value", values_before.iframe_1.session_storage);
  EXPECT_EQ("a.com value", values_before.iframe_2.session_storage);

  EXPECT_EQ("from=a.com", values_before.main_frame.cookies);
  EXPECT_EQ("from=a.com", values_before.iframe_1.cookies);
  EXPECT_EQ("from=a.com", values_before.iframe_2.cookies);

  // Navigate away and then navigate back to the original site using
  // renderer-initiated navigations.
  ASSERT_TRUE(content::NavigateToURLFromRenderer(
      web_contents, b_site_ephemeral_storage_url_));
  ASSERT_TRUE(content::NavigateToURLFromRenderer(
      web_contents, a_site_ephemeral_storage_url_));

  // 3p storages should be empty.
  ValuesFromFrames values_after = GetValuesFromFrames(web_contents);
  EXPECT_EQ("a.com value", values_after.main_frame.local_storage);
  EXPECT_EQ(base::Value(), values_after.iframe_1.local_storage);
  EXPECT_EQ(base::Value(), values_after.iframe_2.local_storage);

  EXPECT_EQ("a.com value", values_after.main_frame.session_storage);
  EXPECT_EQ(base::Value(), values_after.iframe_1.session_storage);
  EXPECT_EQ(base::Value(), values_after.iframe_2.session_storage);

  EXPECT_EQ("from=a.com", values_after.main_frame.cookies);
  EXPECT_EQ("", values_after.iframe_1.cookies);
  EXPECT_EQ("", values_after.iframe_2.cookies);
}

class FirstPartyStorageCleanupSiteDataBrowserTest
    : public EphemeralStorageBrowserTest {
 public:
  FirstPartyStorageCleanupSiteDataBrowserTest() {
    scoped_feature_list_.InitAndEnableFeature(
        brave_shields::features::kBraveShredFeature);
  }

  int GetHistoryCount() {
    history::HistoryService* history_service =
        HistoryServiceFactory::GetForProfile(
            browser()->GetProfile(), ServiceAccessType::IMPLICIT_ACCESS);
    CHECK(history_service);
    // base::RunLoop loop;
    base::CancelableTaskTracker task_tracker;
    base::test::TestFuture<history::HistoryCountResult> future;
    history_service->GetHistoryCount(
        /*begin_time=*/base::Time::UnixEpoch(),
        /*end_time=*/base::Time::Now(),
        history::VisitQuery404sPolicy::kInclude404s, future.GetCallback(),
        &task_tracker);

    auto result = future.Get();
    EXPECT_TRUE(result.success);
    return result.count;
  }

 private:
  base::test::ScopedFeatureList scoped_feature_list_;
};

IN_PROC_BROWSER_TEST_F(FirstPartyStorageCleanupSiteDataBrowserTest,
                       StorageIsCleanedTabsIsClosed) {
  // Open two tabs with different sites.
  WebContents* site_a_tab = LoadURLInNewTab(a_site_ephemeral_storage_url_);
  EXPECT_TRUE(LoadURLInNewTab(a_site_ephemeral_storage_url_));
  WebContents* site_b_tab = LoadURLInNewTab(b_site_ephemeral_storage_url_);
  EXPECT_EQ(browser()->tab_strip_model()->count(), 4);
  ASSERT_TRUE(site_a_tab);
  ASSERT_TRUE(site_b_tab);

  // Set first and third party storage values in both tabs.
  SetValuesInFrames(site_a_tab, "a.com", "from=a.com");
  ValuesFromFrames site_a_tab_values = GetValuesFromFrames(site_a_tab);
  EXPECT_EQ("a.com", site_a_tab_values.main_frame.local_storage);
  EXPECT_EQ("a.com", site_a_tab_values.iframe_1.local_storage);
  EXPECT_EQ("a.com", site_a_tab_values.iframe_2.local_storage);
  SetValuesInFrames(site_b_tab, "b.com", "from=b.com");
  ValuesFromFrames site_b_tab_values = GetValuesFromFrames(site_b_tab);
  EXPECT_EQ("b.com", site_b_tab_values.main_frame.local_storage);
  EXPECT_EQ("b.com", site_b_tab_values.iframe_1.local_storage);
  EXPECT_EQ("b.com", site_b_tab_values.iframe_2.local_storage);

  // Shred site data for site a.com
  auto* profile = browser()->GetProfile();
  auto storage_partition_config = site_a_tab->GetSiteInstance()
                                      ->GetSecurityPrincipal()
                                      .GetStoragePartitionConfig();
  EphemeralStorageServiceFactory::GetInstance()
      ->GetForContext(profile)
      ->CleanupTLDFirstPartyStorage(site_a_tab->GetLastCommittedURL(),
                                    storage_partition_config, true);

  // Wait for the cleanup to finish.
  WaitForCleanupAfterKeepAlive(profile);

  // Check if the tab related to site_a_tab has been closed
  int site_a_tab_index =
      browser()->tab_strip_model()->GetIndexOfWebContents(site_a_tab);
  EXPECT_EQ(TabStripModel::kNoTab, site_a_tab_index);

  // Open site A in new tab again and make sure that the storage is empty.
  site_a_tab = LoadURLInNewTab(a_site_ephemeral_storage_url_);
  auto site_a_tab_values_cleaned = GetValuesFromFrames(site_a_tab);
  EXPECT_EQ(base::Value(), site_a_tab_values_cleaned.main_frame.local_storage);
  EXPECT_EQ(base::Value(), site_a_tab_values_cleaned.iframe_1.local_storage);
  EXPECT_EQ(base::Value(), site_a_tab_values_cleaned.iframe_2.local_storage);

  // Make sure that site B's first and third party storage data exists.
  site_b_tab_values = GetValuesFromFrames(site_b_tab);
  EXPECT_EQ("b.com", site_b_tab_values.main_frame.local_storage);
  EXPECT_EQ("b.com", site_b_tab_values.iframe_1.local_storage);
  EXPECT_EQ("b.com", site_b_tab_values.iframe_2.local_storage);
}

IN_PROC_BROWSER_TEST_F(FirstPartyStorageCleanupSiteDataBrowserTest,
                       ShredClosesTabsWithoutRunningBeforeUnload) {
  WebContents* site_a_tab = LoadURLInNewTab(a_site_ephemeral_storage_url_);
  ASSERT_TRUE(site_a_tab);
  ASSERT_TRUE(content::ExecJs(site_a_tab, R"(
    window.addEventListener('beforeunload', (event) => {
      event.preventDefault();
      event.returnValue = '';
    });
  )"));
  content::PrepContentsForBeforeUnloadTest(site_a_tab);

  auto* profile = browser()->GetProfile();
  EphemeralStorageServiceFactory::GetInstance()
      ->GetForContext(profile)
      ->CleanupTLDFirstPartyStorage(site_a_tab->GetLastCommittedURL(),
                                    site_a_tab->GetSiteInstance()
                                        ->GetSecurityPrincipal()
                                        .GetStoragePartitionConfig(),
                                    true);
  WaitForCleanupAfterKeepAlive(profile);

  // A beforeunload dialog would have kept the tab open.
  EXPECT_TRUE(base::test::RunUntil([&]() {
    return browser()->tab_strip_model()->GetIndexOfWebContents(site_a_tab) ==
           TabStripModel::kNoTab;
  }));
}

IN_PROC_BROWSER_TEST_F(FirstPartyStorageCleanupSiteDataBrowserTest,
                       StorageAndHistoryCleanedTabsIsClosed) {
  // Open two tabs with different sites.
  WebContents* site_a_tab = LoadURLInNewTab(a_site_ephemeral_storage_url_);
  EXPECT_TRUE(LoadURLInNewTab(a_site_ephemeral_storage_url_));
  WebContents* site_b_tab = LoadURLInNewTab(b_site_ephemeral_storage_url_);
  EXPECT_EQ(browser()->tab_strip_model()->count(), 4);
  ASSERT_TRUE(site_a_tab);
  ASSERT_TRUE(site_b_tab);
  // Make sure that both websites are in the history
  EXPECT_EQ(2, GetHistoryCount());

  // Set first and third party storage values in both tabs.
  SetValuesInFrames(site_a_tab, "a.com", "from=a.com");
  ValuesFromFrames site_a_tab_values = GetValuesFromFrames(site_a_tab);
  EXPECT_EQ("a.com", site_a_tab_values.main_frame.local_storage);
  EXPECT_EQ("a.com", site_a_tab_values.iframe_1.local_storage);
  EXPECT_EQ("a.com", site_a_tab_values.iframe_2.local_storage);
  SetValuesInFrames(site_b_tab, "b.com", "from=b.com");
  ValuesFromFrames site_b_tab_values = GetValuesFromFrames(site_b_tab);
  EXPECT_EQ("b.com", site_b_tab_values.main_frame.local_storage);
  EXPECT_EQ("b.com", site_b_tab_values.iframe_1.local_storage);
  EXPECT_EQ("b.com", site_b_tab_values.iframe_2.local_storage);

  // Shred site data for site a.com
  auto* profile = browser()->GetProfile();
  // Enable shred browsing history
  GetBraveShieldsSettingsService()->SetShredBrowsingHistory(true);

  auto storage_partition_config = site_a_tab->GetSiteInstance()
                                      ->GetSecurityPrincipal()
                                      .GetStoragePartitionConfig();
  EphemeralStorageServiceFactory::GetInstance()
      ->GetForContext(profile)
      ->CleanupTLDFirstPartyStorage(site_a_tab->GetLastCommittedURL(),
                                    storage_partition_config, true);

  // Wait for the cleanup to finish.
  WaitForCleanupAfterKeepAlive(profile);

  // Check if the tab related to site_a_tab has been closed
  int site_a_tab_index =
      browser()->tab_strip_model()->GetIndexOfWebContents(site_a_tab);
  EXPECT_EQ(TabStripModel::kNoTab, site_a_tab_index);

  // Make sure that the history only for a.com has been removed
  EXPECT_EQ(1, GetHistoryCount());

  // Open site A in new tab again and make sure that the storage is empty.
  site_a_tab = LoadURLInNewTab(a_site_ephemeral_storage_url_);
  auto site_a_tab_values_cleaned = GetValuesFromFrames(site_a_tab);
  EXPECT_EQ(base::Value(), site_a_tab_values_cleaned.main_frame.local_storage);
  EXPECT_EQ(base::Value(), site_a_tab_values_cleaned.iframe_1.local_storage);
  EXPECT_EQ(base::Value(), site_a_tab_values_cleaned.iframe_2.local_storage);

  // Make sure that site B's first and third party storage data exists.
  site_b_tab_values = GetValuesFromFrames(site_b_tab);
  EXPECT_EQ("b.com", site_b_tab_values.main_frame.local_storage);
  EXPECT_EQ("b.com", site_b_tab_values.iframe_1.local_storage);
  EXPECT_EQ("b.com", site_b_tab_values.iframe_2.local_storage);
}

IN_PROC_BROWSER_TEST_F(FirstPartyStorageCleanupSiteDataBrowserTest,
                       StorageIsCleanedTabsIsClosedForSameDomain) {
  const auto a_site_ephemeral_storage_url =
      https_server_.GetURL("a.com", "/ephemeral_storage.html");
  const auto a_a_site_ephemeral_storage_url =
      https_server_.GetURL("a.a.com", "/ephemeral_storage.html");
  const auto b_a_site_ephemeral_storage_url =
      https_server_.GetURL("b.a.com", "/ephemeral_storage.html");

  // Open tabs with different sites - a.com, a.a.com, b.a.com, and b.com
  WebContents* site_a_tab = LoadURLInNewTab(a_site_ephemeral_storage_url);
  WebContents* site_a_a_tab = LoadURLInNewTab(a_a_site_ephemeral_storage_url);
  WebContents* site_b_a_tab = LoadURLInNewTab(b_a_site_ephemeral_storage_url);
  WebContents* site_b_tab = LoadURLInNewTab(b_site_ephemeral_storage_url_);

  EXPECT_EQ(browser()->tab_strip_model()->count(), 5);
  ASSERT_TRUE(site_a_tab);
  ASSERT_TRUE(site_a_a_tab);
  ASSERT_TRUE(site_b_a_tab);
  ASSERT_TRUE(site_b_tab);

  // Set storage values in main frames only (to avoid iframe complexity)
  // We're primarily testing tab closure behavior, not iframe partitioning
  RenderFrameHost* site_a_main = site_a_tab->GetPrimaryMainFrame();
  RenderFrameHost* site_a_a_main = site_a_a_tab->GetPrimaryMainFrame();
  RenderFrameHost* site_b_a_main = site_b_a_tab->GetPrimaryMainFrame();
  RenderFrameHost* site_b_main = site_b_tab->GetPrimaryMainFrame();

  SetValuesInFrame(site_a_main, "a.com", "from=a.com");
  SetValuesInFrame(site_a_a_main, "a.a.com", "from=a.a.com");
  SetValuesInFrame(site_b_a_main, "b.a.com", "from=b.a.com");
  SetValuesInFrame(site_b_main, "b.com", "from=b.com");

  // Verify that storage values are set correctly before shredding
  ValuesFromFrame site_a_tab_values = GetValuesFromFrame(site_a_main);
  ValuesFromFrame site_a_a_tab_values = GetValuesFromFrame(site_a_a_main);
  ValuesFromFrame site_b_a_tab_values = GetValuesFromFrame(site_b_a_main);
  ValuesFromFrame site_b_tab_values = GetValuesFromFrame(site_b_main);

  EXPECT_EQ("a.com", site_a_tab_values.local_storage);
  EXPECT_EQ("a.com", site_a_tab_values.session_storage);
  EXPECT_EQ("from=a.com", site_a_tab_values.cookies);

  EXPECT_EQ("a.a.com", site_a_a_tab_values.local_storage);
  EXPECT_EQ("a.a.com", site_a_a_tab_values.session_storage);
  EXPECT_EQ("from=a.a.com", site_a_a_tab_values.cookies);

  EXPECT_EQ("b.a.com", site_b_a_tab_values.local_storage);
  EXPECT_EQ("b.a.com", site_b_a_tab_values.session_storage);
  EXPECT_EQ("from=b.a.com", site_b_a_tab_values.cookies);

  EXPECT_EQ("b.com", site_b_tab_values.local_storage);
  EXPECT_EQ("b.com", site_b_tab_values.session_storage);
  EXPECT_EQ("from=b.com", site_b_tab_values.cookies);

  // Shred site data for a.com - this should close tabs for a.com, a.a.com, and
  // b.a.com
  auto* profile = browser()->GetProfile();
  auto storage_partition_config = site_a_tab->GetSiteInstance()
                                      ->GetSecurityPrincipal()
                                      .GetStoragePartitionConfig();
  EphemeralStorageServiceFactory::GetInstance()
      ->GetForContext(profile)
      ->CleanupTLDFirstPartyStorage(site_a_tab->GetLastCommittedURL(),
                                    storage_partition_config, true);

  // Wait for the cleanup to finish.
  WaitForCleanupAfterKeepAlive(profile);

  // Check that tabs for a.com, a.a.com, and b.a.com have been closed
  EXPECT_EQ(TabStripModel::kNoTab,
            browser()->tab_strip_model()->GetIndexOfWebContents(site_a_tab));
  EXPECT_EQ(TabStripModel::kNoTab,
            browser()->tab_strip_model()->GetIndexOfWebContents(site_a_a_tab));
  EXPECT_EQ(TabStripModel::kNoTab,
            browser()->tab_strip_model()->GetIndexOfWebContents(site_b_a_tab));

  // Make sure that b.com remains open
  EXPECT_NE(TabStripModel::kNoTab,
            browser()->tab_strip_model()->GetIndexOfWebContents(site_b_tab));

  // Verify that b.com tab still has its data intact
  site_b_tab_values = GetValuesFromFrame(site_b_main);
  EXPECT_EQ("b.com", site_b_tab_values.local_storage);
  EXPECT_EQ("b.com", site_b_tab_values.session_storage);
  EXPECT_EQ("from=b.com", site_b_tab_values.cookies);

  // Open new tabs for the shredded domains and verify their storage is empty
  WebContents* new_site_a_tab = LoadURLInNewTab(a_site_ephemeral_storage_url);
  WebContents* new_site_a_a_tab =
      LoadURLInNewTab(a_a_site_ephemeral_storage_url);
  WebContents* new_site_b_a_tab =
      LoadURLInNewTab(b_a_site_ephemeral_storage_url);

  // All shredded domains should have empty storage
  ExpectValuesFromFrameAreEmpty(
      FROM_HERE, GetValuesFromFrame(new_site_a_tab->GetPrimaryMainFrame()));
  ExpectValuesFromFrameAreEmpty(
      FROM_HERE, GetValuesFromFrame(new_site_a_a_tab->GetPrimaryMainFrame()));
  ExpectValuesFromFrameAreEmpty(
      FROM_HERE, GetValuesFromFrame(new_site_b_a_tab->GetPrimaryMainFrame()));
}

IN_PROC_BROWSER_TEST_F(FirstPartyStorageCleanupSiteDataBrowserTest,
                       DoNotCleanupStorageIfShieldsDisabledOnAnySubdomain) {
  const auto a_site_ephemeral_storage_url =
      https_server_.GetURL("a.com", "/ephemeral_storage.html");
  const auto a_a_site_ephemeral_storage_url =
      https_server_.GetURL("a.a.com", "/ephemeral_storage.html");

  brave_shields::SetBraveShieldsEnabled(content_settings(), false,
                                        a_a_site_ephemeral_storage_url);

  // Open tabs with different sites - a.com, a.a.com, b.a.com, and b.com
  WebContents* site_a_tab = LoadURLInNewTab(a_site_ephemeral_storage_url);
  WebContents* site_a_a_tab = LoadURLInNewTab(a_a_site_ephemeral_storage_url);

  EXPECT_EQ(browser()->tab_strip_model()->count(), 3);
  ASSERT_TRUE(site_a_tab);
  ASSERT_TRUE(site_a_a_tab);

  // Set storage values in main frames only (to avoid iframe complexity)
  // We're primarily testing tab closure behavior, not iframe partitioning
  RenderFrameHost* site_a_main = site_a_tab->GetPrimaryMainFrame();
  RenderFrameHost* site_a_a_main = site_a_a_tab->GetPrimaryMainFrame();

  SetValuesInFrame(site_a_main, "a.com", "from=a.com");
  SetValuesInFrame(site_a_a_main, "a.a.com", "from=a.a.com");

  // Verify that storage values are set correctly before shredding
  ValuesFromFrame site_a_tab_values = GetValuesFromFrame(site_a_main);
  ValuesFromFrame site_a_a_tab_values = GetValuesFromFrame(site_a_a_main);

  EXPECT_EQ("a.com", site_a_tab_values.local_storage);
  EXPECT_EQ("a.com", site_a_tab_values.session_storage);
  EXPECT_EQ("from=a.com", site_a_tab_values.cookies);

  EXPECT_EQ("a.a.com", site_a_a_tab_values.local_storage);
  EXPECT_EQ("a.a.com", site_a_a_tab_values.session_storage);
  EXPECT_EQ("from=a.a.com", site_a_a_tab_values.cookies);

  // Try to Shred site data for a.com - this should not be executed as shields
  // are disabled on a.a.com
  auto* profile = browser()->GetProfile();
  auto storage_partition_config = site_a_tab->GetSiteInstance()
                                      ->GetSecurityPrincipal()
                                      .GetStoragePartitionConfig();
  EphemeralStorageServiceFactory::GetInstance()
      ->GetForContext(profile)
      ->CleanupTLDFirstPartyStorage(site_a_tab->GetLastCommittedURL(),
                                    storage_partition_config, false);

  // Wait for the cleanup to finish.
  WaitForCleanupAfterKeepAlive(profile);

  // Check that tabs for a.com, a.a.com, and b.a.com have not been closed
  EXPECT_NE(TabStripModel::kNoTab,
            browser()->tab_strip_model()->GetIndexOfWebContents(site_a_tab));
  EXPECT_NE(TabStripModel::kNoTab,
            browser()->tab_strip_model()->GetIndexOfWebContents(site_a_a_tab));
}
