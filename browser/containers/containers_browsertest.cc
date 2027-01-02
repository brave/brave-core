/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/location.h"
#include "base/scoped_observation.h"
#include "base/strings/string_split.h"
#include "base/test/run_until.h"
#include "base/test/test_future.h"
#include "base/threading/thread_restrictions.h"
#include "brave/browser/browsing_data/brave_clear_browsing_data.h"
#include "brave/browser/containers/containers_service_factory.h"
#include "brave/browser/containers/used_container_storage_partitions.h"
#include "brave/browser/ui/browser_commands.h"
#include "brave/browser/ui/tabs/brave_tab_prefs.h"
#include "brave/browser/ui/views/tabs/brave_new_tab_button.h"
#include "brave/browser/ui/views/tabs/brave_tab.h"
#include "brave/components/containers/content/browser/storage_partition_utils.h"
#include "brave/components/containers/core/browser/container_specifier.h"
#include "brave/components/containers/core/browser/containers_service.h"
#include "brave/components/containers/core/browser/containers_test_utils.h"
#include "brave/components/containers/core/browser/prefs.h"
#include "brave/components/containers/core/browser/temporary_container.h"
#include "brave/components/containers/core/common/features.h"
#include "brave/components/containers/core/common/switches.h"
#include "brave/components/containers/core/mojom/containers.mojom.h"
#include "brave/grit/brave_generated_resources.h"
#include "chrome/browser/background_fetch/background_fetch_delegate_factory.h"
#include "chrome/browser/background_fetch/background_fetch_delegate_impl.h"
#include "chrome/browser/browsing_data/chrome_browsing_data_remover_constants.h"
#include "chrome/browser/prefs/session_startup_pref.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/renderer_context_menu/render_view_context_menu_test_util.h"
#include "chrome/browser/sessions/exit_type_service.h"
#include "chrome/browser/sessions/tab_restore_service_factory.h"
#include "chrome/browser/ui/actions/chrome_action_id.h"
#include "chrome/browser/ui/browser_actions.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/pinned_tab_codec.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/horizontal_tab_strip_region_view.h"
#include "chrome/browser/ui/views/frame/toolbar_button_provider.h"
#include "chrome/browser/ui/views/location_bar/icon_label_bubble_view.h"
#include "chrome/browser/ui/views/page_action/page_action_view.h"
#include "chrome/browser/ui/views/page_action/test_support/page_action_test_accessor.h"
#include "chrome/browser/ui/views/tabs/hovercard/tab_hover_card_bubble_view.h"
#include "chrome/browser/ui/views/tabs/hovercard/tab_hover_card_test_util.h"
#include "chrome/browser/ui/views/tabs/tab_strip.h"
#include "chrome/browser/ui/zoom/chrome_zoom_level_prefs.h"
#include "chrome/browser/web_applications/test/os_integration_test_override_impl.h"
#include "chrome/browser/web_applications/test/web_app_install_test_utils.h"
#include "chrome/browser/web_applications/web_app_command_scheduler.h"
#include "chrome/browser/web_applications/web_app_provider.h"
#include "chrome/common/pref_names.h"
#include "chrome/common/webui_url_constants.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/browsing_data/core/pref_names.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/offline_items_collection/core/launch_location.h"
#include "components/offline_items_collection/core/offline_content_provider.h"
#include "components/offline_items_collection/core/offline_item.h"
#include "components/offline_items_collection/core/open_params.h"
#include "components/permissions/permission_request_manager.h"
#include "components/permissions/request_type.h"
#include "components/permissions/test/mock_permission_prompt_factory.h"
#include "components/prefs/pref_service.h"
#include "components/services/app_service/public/cpp/app_launch_util.h"
#include "components/sessions/core/tab_restore_service.h"
#include "components/tabs/public/tab_interface.h"
#include "components/webapps/common/web_app_id.h"
#include "content/public/browser/browsing_data_remover.h"
#include "content/public/browser/content_browser_client.h"
#include "content/public/browser/hid_delegate.h"
#include "content/public/browser/host_zoom_map.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/security_principal.h"
#include "content/public/browser/storage_partition.h"
#include "content/public/browser/storage_partition_config.h"
#include "content/public/common/content_client.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/browsing_data_remover_test_util.h"
#include "content/public/test/test_navigation_observer.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "services/network/public/cpp/network_switches.h"
#include "third_party/abseil-cpp/absl/strings/str_format.h"
#include "third_party/blink/public/common/page/page_zoom.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/actions/actions.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/mojom/window_open_disposition.mojom.h"
#include "ui/events/base_event_utils.h"
#include "ui/events/event_constants.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/animation_test_api.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/menu/menu_controller.h"
#include "ui/views/test/button_test_api.h"
#include "ui/views/test/views_test_utils.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace containers {

namespace {

constexpr char kTestContainerId[] = "test-container-id";

constexpr char kFarblingPluginsStringScript[] =
    "Array.from(navigator.plugins).map(p => p.name).join(',');";

// Name of the container seeded by tests that exercise the --container switch.
constexpr char kNamedContainerName[] = "Command Line Named Container";

std::vector<std::string> GetEchoedHeaders(content::WebContents* web_contents) {
  const std::string response_body =
      content::EvalJs(web_contents, "document.body.textContent")
          .ExtractString();
  return base::SplitString(response_body, "\n", base::TRIM_WHITESPACE,
                           base::SPLIT_WANT_NONEMPTY);
}

// Returns the storage partition config of the tab at `index`, after waiting for
// it to finish loading, or std::nullopt if the tab can't be loaded. `location`
// is the caller's location, reported via SCOPED_TRACE.
std::optional<content::StoragePartitionConfig> GetStoragePartitionConfigOfTabAt(
    BrowserWindowInterface* browser,
    int index,
    const base::Location& location = base::Location::Current()) {
  SCOPED_TRACE(location.ToString());
  content::WebContents* web_contents =
      browser->tab_strip_model()->GetWebContentsAt(index);
  if (!web_contents) {
    ADD_FAILURE() << "No tab at index " << index;
    return std::nullopt;
  }
  if (!content::WaitForLoadStop(web_contents)) {
    ADD_FAILURE() << "Failed to load the tab at index " << index
                  << ": url=" << web_contents->GetLastCommittedURL()
                  << " visible_url=" << web_contents->GetVisibleURL();
    return std::nullopt;
  }
  return web_contents->GetPrimaryMainFrame()
      ->GetStoragePartition()
      ->GetConfig();
}

// Returns the container partition name of the tab at `index`, or std::nullopt
// if the tab can't be loaded or is not in a containers storage partition.
std::optional<std::string> GetContainerPartitionNameOfTabAt(
    BrowserWindowInterface* browser,
    int index,
    const base::Location& location = base::Location::Current()) {
  SCOPED_TRACE(location.ToString());
  const std::optional<content::StoragePartitionConfig> config =
      GetStoragePartitionConfigOfTabAt(browser, index, location);
  if (!config) {
    return std::nullopt;
  }
  if (config->partition_domain() != kContainersStoragePartitionDomain) {
    ADD_FAILURE() << "Tab at index " << index
                  << " is not in a containers storage partition: "
                  << config->partition_domain();
    return std::nullopt;
  }
  return config->partition_name();
}

class OfflineItemAddedWaiter
    : public offline_items_collection::OfflineContentProvider::Observer {
 public:
  explicit OfflineItemAddedWaiter(
      offline_items_collection::OfflineContentProvider* provider) {
    observation_.Observe(provider);
  }

  offline_items_collection::ContentId Wait() { return item_id_.Take(); }

  void OnItemsAdded(
      const offline_items_collection::OfflineContentProvider::OfflineItemList&
          items) override {
    if (!item_id_.IsReady() && !items.empty()) {
      item_id_.SetValue(items.front().id);
    }
  }
  void OnItemRemoved(const offline_items_collection::ContentId& id) override {}
  void OnItemUpdated(const offline_items_collection::OfflineItem& item,
                     const std::optional<offline_items_collection::UpdateDelta>&
                         update_delta) override {}
  void OnContentProviderGoingDown() override { observation_.Reset(); }

 private:
  base::ScopedObservation<
      offline_items_collection::OfflineContentProvider,
      offline_items_collection::OfflineContentProvider::Observer>
      observation_{this};
  base::test::TestFuture<offline_items_collection::ContentId> item_id_;
};

}  // namespace

class ContainersBrowserTest : public InProcessBrowserTest {
 public:
  ContainersBrowserTest() : https_server_(net::EmbeddedTestServer::TYPE_HTTPS) {
    feature_list_.InitAndEnableFeature(features::kContainers);
    https_server_.SetSSLConfig(net::EmbeddedTestServer::CERT_TEST_NAMES);

    // Register a request handler for serving test HTML content
    https_server_.AddDefaultHandlers(
        base::FilePath(FILE_PATH_LITERAL("brave/test/data")));

    EXPECT_TRUE(https_server_.Start());
  }

  ~ContainersBrowserTest() override = default;

  void SetUp() override {
    set_open_about_blank_on_browser_launch(false);
    InProcessBrowserTest::SetUp();
  }

  void SetUpCommandLine(base::CommandLine* command_line) override {
    InProcessBrowserTest::SetUpCommandLine(command_line);
    // Startup navigations for command line URLs run before SetUpOnMainThread
    // installs the host resolver rules, so every host has to be mapped here
    // too, not just port 443.
    command_line->AppendSwitchASCII(
        network::switches::kHostResolverRules,
        absl::StrFormat("MAP *:443 127.0.0.1:%d,MAP * 127.0.0.1",
                        https_server_.port()));
  }

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");
    SetContainersEnabled(true, browser()->GetProfile()->GetPrefs());
  }

  // JavaScript helper to set a cookie
  std::string SetCookieJS(const std::string& name, const std::string& value) {
    return absl::StrFormat(
        "document.cookie = `%s=%s; path=/; SameSite=None; Secure; expires=Wed "
        "Jan 01 2038 00:00:00 GMT`; "
        "document.cookie;",
        name, value);
  }

  // JavaScript helper to get all cookies
  std::string GetCookiesJS() { return "document.cookie;"; }

  // JavaScript helper to set localStorage item
  std::string SetLocalStorageJS(const std::string& key,
                                const std::string& value) {
    return content::JsReplace(
        "localStorage.setItem($1, $2); "
        "localStorage.getItem($1);",
        key, value);
  }

  // JavaScript helper to get localStorage item
  std::string GetLocalStorageJS(const std::string& key) {
    return content::JsReplace("localStorage.getItem($1);", key);
  }

  // JavaScript helper to set sessionStorage item
  std::string SetSessionStorageJS(const std::string& key,
                                  const std::string& value) {
    return content::JsReplace(
        "sessionStorage.setItem($1, $2); "
        "sessionStorage.getItem($1);",
        key, value);
  }

  // JavaScript helper to get sessionStorage item
  std::string GetSessionStorageJS(const std::string& key) {
    return content::JsReplace("sessionStorage.getItem($1);", key);
  }

  // JavaScript helper to set IndexedDB item
  std::string SetIndexedDBJS(const std::string& key, const std::string& value) {
    return content::JsReplace(
        "new Promise((resolve, reject) => {"
        "  const request = indexedDB.open('testDB', 1);"
        "  request.onerror = (e) => reject(e.target.error);"
        "  request.onsuccess = () => {"
        "    const db = request.result;"
        "    const transaction = db.transaction(['testStore'], 'readwrite');"
        "    const store = transaction.objectStore('testStore');"
        "    const putRequest = store.put($1, $2);"
        "    putRequest.onsuccess = () => resolve(true);"
        "    putRequest.onerror = (e) => reject(e.target.error);"
        "  };"
        "  request.onupgradeneeded = () => {"
        "    const db = request.result;"
        "    if (!db.objectStoreNames.contains('testStore')) {"
        "      db.createObjectStore('testStore');"
        "    }"
        "  };"
        "});",
        value, key);
  }

  // JavaScript helper to get IndexedDB item
  std::string GetIndexedDBJS(const std::string& key) {
    return content::JsReplace(
        "new Promise((resolve, reject) => {"
        "  const request = indexedDB.open('testDB', 1);"
        "  request.onerror = (e) => reject(e.target.error);"
        "  request.onsuccess = () => {"
        "    const db = request.result;"
        "    const transaction = db.transaction(['testStore'], 'readonly');"
        "    const store = transaction.objectStore('testStore');"
        "    const getRequest = store.get($1);"
        "    getRequest.onsuccess = () => resolve(getRequest.result || null);"
        "    getRequest.onerror = (e) => reject(e.target.error);"
        "  };"
        "  request.onupgradeneeded = () => {"
        "    const db = request.result;"
        "    if (!db.objectStoreNames.contains('testStore')) {"
        "      db.createObjectStore('testStore');"
        "    }"
        "  };"
        "});",
        key);
  }

  // JavaScript helper to clear all storage
  std::string ClearAllStorageJS() {
    return "localStorage.clear(); sessionStorage.clear(); 'cleared';";
  }

  // JavaScript helper to register a service worker
  std::string RegisterServiceWorkerJS(const std::string& script_url,
                                      const std::string& scope) {
    return content::JsReplace(
        "new Promise((resolve, reject) => {"
        "  navigator.serviceWorker.register($1, {scope: $2})"
        "    .then(registration => {"
        "      console.log('Service worker registered:', registration);"
        "      resolve('registered');"
        "    })"
        "    .catch(error => {"
        "      console.error('Service worker registration failed:', error);"
        "      reject(error.toString());"
        "    });"
        "});",
        script_url, scope);
  }

  // JavaScript helper to check if a service worker is registered
  std::string CheckServiceWorkerRegisteredJS(const std::string& scope) {
    return content::JsReplace(
        "new Promise((resolve) => {"
        "  navigator.serviceWorker.getRegistrations().then(registrations => {"
        "    const matching = registrations.filter(reg => reg.scope === $1);"
        "    resolve(matching.length > 0 ? 'registered' : 'not_registered');"
        "  });"
        "});",
        scope);
  }

  // JavaScript helper to get service worker registration count
  std::string GetServiceWorkerRegistrationCountJS() {
    return "new Promise((resolve) => {"
           "  navigator.serviceWorker.getRegistrations().then(registrations => "
           "{"
           "    resolve(registrations.length);"
           "  });"
           "});";
  }

  // JavaScript helper to unregister all service workers
  std::string UnregisterAllServiceWorkersJS() {
    return "new Promise((resolve) => {"
           "  navigator.serviceWorker.getRegistrations().then(registrations => "
           "{"
           "    const promises = registrations.map(reg => reg.unregister());"
           "    Promise.all(promises).then(() => resolve('unregistered'));"
           "  });"
           "});";
  }

  ContainersService* GetContainersService() {
    return ContainersServiceFactory::GetForProfile(browser()->GetProfile());
  }

  void SetBraveNewTabButtonSkipContainersContextMenuRunForTesting(
      BraveNewTabButton* new_tab_button,
      bool skip) {
    new_tab_button->skip_containers_context_menu_runner_for_testing_ = true;
  }

  bool BraveNewTabButtonHasPreparedContainersContextMenu(
      BraveNewTabButton* new_tab_button) {
    return new_tab_button->containers_context_menu_runner_ &&
           new_tab_button->containers_menu_model_;
  }

  bool IsContainersStorageDirectoryEmpty() {
    base::ScopedAllowBlockingForTesting allow_blocking_for_testing;
    base::FilePath storage_path =
        browser()
            ->GetProfile()
            ->GetPath()
            .AppendASCII("Storage")
            .AppendASCII("ext")
            .AppendASCII(containers::kContainersStoragePartitionDomain);
    return !base::PathExists(storage_path) ||
           base::IsDirectoryEmpty(storage_path);
  }

  content::WebContents* OpenUrlInContainerTab(const GURL& url,
                                              const std::string& container_id) {
    NavigateParams params(browser(), url, ui::PAGE_TRANSITION_LINK);
    params.disposition = ui::mojom::WindowOpenDisposition::kNewForegroundTab;
    params.storage_partition_config = content::StoragePartitionConfig::Create(
        browser()->GetProfile(), kContainersStoragePartitionDomain,
        container_id, browser()->GetProfile()->IsOffTheRecord());
    ui_test_utils::NavigateToURL(&params);
    return browser()->tab_strip_model()->GetActiveWebContents();
  }

  struct PartitionSiteData {
    std::string cookie_name;
    std::string cookie_value;
    std::string storage_key;
    std::string storage_value;
  };

  void SetPartitionSiteData(content::WebContents* web_contents,
                            const PartitionSiteData& data,
                            const GURL& worker_url,
                            const std::string& scope) {
    ASSERT_TRUE(web_contents);
    ASSERT_TRUE(content::ExecJs(
        web_contents, SetCookieJS(data.cookie_name, data.cookie_value)));
    ASSERT_TRUE(content::ExecJs(
        web_contents, SetLocalStorageJS(data.storage_key, data.storage_value)));
    ASSERT_TRUE(content::ExecJs(
        web_contents,
        SetSessionStorageJS(data.storage_key, data.storage_value)));
    ASSERT_TRUE(content::ExecJs(
        web_contents, RegisterServiceWorkerJS(worker_url.spec(), scope)));
  }

  void ExpectPartitionSiteDataPresent(content::WebContents* web_contents,
                                      const PartitionSiteData& data,
                                      const std::string& scope) {
    ASSERT_TRUE(web_contents);
    const std::string cookie_fragment =
        base::StrCat({data.cookie_name, "=", data.cookie_value});
    content::EvalJsResult cookies =
        content::EvalJs(web_contents, GetCookiesJS());
    ASSERT_TRUE(cookies.is_ok());
    EXPECT_NE(std::string::npos, cookies.ExtractString().find(cookie_fragment));
    EXPECT_EQ(
        data.storage_value,
        content::EvalJs(web_contents, GetLocalStorageJS(data.storage_key)));
    EXPECT_EQ(
        data.storage_value,
        content::EvalJs(web_contents, GetSessionStorageJS(data.storage_key)));
    EXPECT_EQ(
        "registered",
        content::EvalJs(web_contents, CheckServiceWorkerRegisteredJS(scope)));
    EXPECT_EQ(1, content::EvalJs(web_contents,
                                 GetServiceWorkerRegistrationCountJS()));
  }

  bool IsPartitionSiteDataCleared(content::WebContents* web_contents,
                                  const PartitionSiteData& data,
                                  const std::string& scope) {
    if (!web_contents) {
      return false;
    }
    const std::string cookie_fragment =
        base::StrCat({data.cookie_name, "=", data.cookie_value});
    content::EvalJsResult cookies =
        content::EvalJs(web_contents, GetCookiesJS());
    if (!cookies.is_ok() ||
        cookies.ExtractString().find(cookie_fragment) != std::string::npos) {
      return false;
    }
    if (content::EvalJs(web_contents, GetLocalStorageJS(data.storage_key)) !=
        base::Value()) {
      return false;
    }
    if (content::EvalJs(web_contents, GetSessionStorageJS(data.storage_key)) !=
        base::Value()) {
      return false;
    }
    if (content::EvalJs(web_contents, CheckServiceWorkerRegisteredJS(scope)) !=
        "not_registered") {
      return false;
    }
    return content::EvalJs(web_contents,
                           GetServiceWorkerRegistrationCountJS()) == 0;
  }

  void ExpectPartitionSiteDataClearedEventually(
      content::WebContents* web_contents,
      const PartitionSiteData& data,
      const std::string& scope) {
    EXPECT_TRUE(base::test::RunUntil([&]() {
      return IsPartitionSiteDataCleared(web_contents, data, scope);
    }));
  }

  void RemoveSiteDataAndWait() {
    content::BrowsingDataRemover* remover =
        browser()->GetProfile()->GetBrowsingDataRemover();
    content::BrowsingDataRemoverCompletionObserver completion_observer(remover);
    remover->RemoveAndReply(
        base::Time(), base::Time::Max(),
        chrome_browsing_data_remover::DATA_TYPE_SITE_DATA,
        content::BrowsingDataRemover::ORIGIN_TYPE_UNPROTECTED_WEB,
        &completion_observer);
    completion_observer.BlockUntilCompletion();
  }

  void ExpectUsedContainerStoragePartitionConfigsMatch(
      const std::vector<std::string>& expected_ids) {
    Profile* profile = browser()->GetProfile();
    std::vector<content::StoragePartitionConfig> configs =
        GetUsedContainerStoragePartitionConfigs(profile);
    ASSERT_EQ(expected_ids.size(), configs.size());
    for (const std::string& id : expected_ids) {
      SCOPED_TRACE(id);
      const content::StoragePartitionConfig expected =
          content::StoragePartitionConfig::Create(
              profile, kContainersStoragePartitionDomain, id,
              profile->IsOffTheRecord());
      EXPECT_TRUE(std::ranges::any_of(
          configs, [&](const auto& config) { return config == expected; }));
    }
  }

 protected:
  base::test::ScopedFeatureList feature_list_;
  net::EmbeddedTestServer https_server_;
};

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest, IsolateCookiesAndStorage) {
  const GURL url("https://a.test/simple.html");

  // Navigate to URL without container
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  content::WebContents* web_contents_default =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(web_contents_default);

  // Set storage data in the default storage partition
  EXPECT_TRUE(content::ExecJs(web_contents_default,
                              SetCookieJS("test_cookie", "value_a")));
  EXPECT_TRUE(content::ExecJs(web_contents_default,
                              SetLocalStorageJS("test_key", "value_a")));
  EXPECT_TRUE(content::ExecJs(web_contents_default,
                              SetSessionStorageJS("test_key", "value_a")));

  // Set IndexedDB data in the default storage partition
  EXPECT_TRUE(content::ExecJs(web_contents_default,
                              SetIndexedDBJS("test_key", "value_a")));

  // Verify storage data is set correctly in the default storage partition
  content::EvalJsResult cookie_result =
      content::EvalJs(web_contents_default, GetCookiesJS());
  EXPECT_TRUE(cookie_result.ExtractString().find("test_cookie=value_a") !=
              std::string::npos);

  EXPECT_EQ("value_a", content::EvalJs(web_contents_default,
                                       GetLocalStorageJS("test_key")));
  EXPECT_EQ("value_a", content::EvalJs(web_contents_default,
                                       GetSessionStorageJS("test_key")));
  EXPECT_EQ("value_a",
            content::EvalJs(web_contents_default, GetIndexedDBJS("test_key")));

  // Open a new tab with a different storage partition
  NavigateParams params(browser(), url, ui::PAGE_TRANSITION_LINK);
  params.disposition = ui::mojom::WindowOpenDisposition::kNewForegroundTab;
  params.storage_partition_config = content::StoragePartitionConfig::Create(
      browser()->GetProfile(), kContainersStoragePartitionDomain, "container-a",
      browser()->GetProfile()->IsOffTheRecord());
  ui_test_utils::NavigateToURL(&params);

  content::WebContents* web_contents_container_a =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(web_contents_container_a);

  // Verify that the new container doesn't have access to the first container's
  // storage
  content::EvalJsResult cookie_result_a =
      content::EvalJs(web_contents_container_a, GetCookiesJS());
  EXPECT_TRUE(cookie_result_a.ExtractString().find("test_cookie=value_a") ==
              std::string::npos);

  EXPECT_EQ(base::Value(), content::EvalJs(web_contents_container_a,
                                           GetLocalStorageJS("test_key")));
  EXPECT_EQ(base::Value(), content::EvalJs(web_contents_container_a,
                                           GetSessionStorageJS("test_key")));
  EXPECT_EQ(base::Value(), content::EvalJs(web_contents_container_a,
                                           GetIndexedDBJS("test_key")));

  // Set different storage data in the container
  EXPECT_TRUE(content::ExecJs(web_contents_container_a,
                              SetCookieJS("test_cookie", "value_b")));
  EXPECT_TRUE(content::ExecJs(web_contents_container_a,
                              SetLocalStorageJS("test_key", "value_b")));
  EXPECT_TRUE(content::ExecJs(web_contents_container_a,
                              SetSessionStorageJS("test_key", "value_b")));
  EXPECT_TRUE(content::ExecJs(web_contents_container_a,
                              SetIndexedDBJS("test_key", "value_b")));

  // Verify container has its own data
  cookie_result_a = content::EvalJs(web_contents_container_a, GetCookiesJS());
  EXPECT_TRUE(cookie_result_a.ExtractString().find("test_cookie=value_b") !=
              std::string::npos);
  EXPECT_EQ("value_b", content::EvalJs(web_contents_container_a,
                                       GetLocalStorageJS("test_key")));
  EXPECT_EQ("value_b", content::EvalJs(web_contents_container_a,
                                       GetSessionStorageJS("test_key")));
  EXPECT_EQ("value_b", content::EvalJs(web_contents_container_a,
                                       GetIndexedDBJS("test_key")));

  // Check the data in default tab to container and verify its data is unchanged
  content::EvalJsResult cookie_result_default =
      content::EvalJs(web_contents_default, GetCookiesJS());
  EXPECT_TRUE(cookie_result_default.ExtractString().find(
                  "test_cookie=value_a") != std::string::npos);
  EXPECT_EQ("value_a", content::EvalJs(web_contents_default,
                                       GetLocalStorageJS("test_key")));
  EXPECT_EQ("value_a", content::EvalJs(web_contents_default,
                                       GetSessionStorageJS("test_key")));
  EXPECT_EQ("value_a",
            content::EvalJs(web_contents_default, GetIndexedDBJS("test_key")));

  // Verify default storage partition doesn't have access to container's data
  EXPECT_TRUE(cookie_result_default.ExtractString().find(
                  "test_cookie=value_b") == std::string::npos);

  // Open a new tab with a different storage partition
  NavigateParams params_b(browser(), url, ui::PAGE_TRANSITION_LINK);
  params_b.disposition = ui::mojom::WindowOpenDisposition::kNewForegroundTab;
  params_b.storage_partition_config = content::StoragePartitionConfig::Create(
      browser()->GetProfile(), kContainersStoragePartitionDomain, "container-b",
      browser()->GetProfile()->IsOffTheRecord());
  ui_test_utils::NavigateToURL(&params_b);

  content::WebContents* web_contents_container_b =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(web_contents_container_b);

  // Verify that the new container doesn't have access to the first container's
  // storage
  content::EvalJsResult cookie_result_b =
      content::EvalJs(web_contents_container_b, GetCookiesJS());
  EXPECT_TRUE(cookie_result_b.ExtractString().find("test_cookie=value_a") ==
              std::string::npos);
  EXPECT_EQ(base::Value(), content::EvalJs(web_contents_container_b,
                                           GetLocalStorageJS("test_key")));
  EXPECT_EQ(base::Value(), content::EvalJs(web_contents_container_b,
                                           GetSessionStorageJS("test_key")));
  EXPECT_EQ(base::Value(), content::EvalJs(web_contents_container_b,
                                           GetIndexedDBJS("test_key")));
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest,
                       PRE_StoragePersistenceAcrossSessions) {
  const GURL url("https://a.test/simple.html");

  // Navigate to the page
  NavigateParams params(browser(), url, ui::PAGE_TRANSITION_LINK);
  params.disposition = ui::mojom::WindowOpenDisposition::kNewForegroundTab;
  params.storage_partition_config = content::StoragePartitionConfig::Create(
      browser()->GetProfile(), kContainersStoragePartitionDomain,
      kTestContainerId, browser()->GetProfile()->IsOffTheRecord());
  ui_test_utils::NavigateToURL(&params);

  content::WebContents* web_contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(web_contents);

  // Set persistent storage data
  EXPECT_TRUE(content::ExecJs(
      web_contents, SetCookieJS("persistent_cookie", "persistent_value")));
  EXPECT_TRUE(content::ExecJs(
      web_contents, SetLocalStorageJS("persistent_key", "persistent_value")));

  EXPECT_TRUE(content::ExecJs(
      web_contents, SetIndexedDBJS("persistent_key", "persistent_value")));

  // Verify data is set
  content::EvalJsResult cookie_result =
      content::EvalJs(web_contents, GetCookiesJS());
  EXPECT_TRUE(cookie_result.ExtractString().find(
                  "persistent_cookie=persistent_value") != std::string::npos);

  EXPECT_EQ("persistent_value",
            content::EvalJs(web_contents, GetLocalStorageJS("persistent_key")));
  EXPECT_EQ("persistent_value",
            content::EvalJs(web_contents, GetIndexedDBJS("persistent_key")));
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest,
                       StoragePersistenceAcrossSessions) {
  const GURL url("https://a.test/simple.html");

  // Navigate to the page
  NavigateParams params(browser(), url, ui::PAGE_TRANSITION_LINK);
  params.disposition = ui::mojom::WindowOpenDisposition::kNewForegroundTab;
  params.storage_partition_config = content::StoragePartitionConfig::Create(
      browser()->GetProfile(), kContainersStoragePartitionDomain,
      kTestContainerId, browser()->GetProfile()->IsOffTheRecord());
  ui_test_utils::NavigateToURL(&params);

  content::WebContents* web_contents_reloaded =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(web_contents_reloaded);

  // Verify persistent data is still available after reload
  content::EvalJsResult cookie_result_reloaded =
      content::EvalJs(web_contents_reloaded, GetCookiesJS());
  EXPECT_TRUE(cookie_result_reloaded.ExtractString().find(
                  "persistent_cookie=persistent_value") != std::string::npos);

  EXPECT_EQ("persistent_value",
            content::EvalJs(web_contents_reloaded,
                            GetLocalStorageJS("persistent_key")));
  EXPECT_EQ(
      "persistent_value",
      content::EvalJs(web_contents_reloaded, GetIndexedDBJS("persistent_key")));
}

// With the container still in the synced list, the first navigation in a
// container tab records a used snapshot via ContainerTabTracker. After the
// synced entry is removed, session restore still exposes the partition on the
// navigation entry and GetRuntimeContainerById resolves metadata from used
// prefs.
IN_PROC_BROWSER_TEST_F(ContainersBrowserTest,
                       PRE_RuntimeContainerAvailableAfterSyncedRemovalRestart) {
  std::vector<containers::mojom::ContainerPtr> synced;
  synced.push_back(containers::mojom::Container::New(
      kTestContainerId, "ReadableName", containers::mojom::Icon::kWork,
      SK_ColorRED));
  SetContainersToPrefs(synced, *browser()->GetProfile()->GetPrefs());

  const GURL url("https://a.test/simple.html");
  NavigateParams params(browser(), url, ui::PAGE_TRANSITION_LINK);
  params.disposition = ui::mojom::WindowOpenDisposition::kNewForegroundTab;
  params.storage_partition_config = content::StoragePartitionConfig::Create(
      browser()->GetProfile(), kContainersStoragePartitionDomain,
      kTestContainerId, browser()->GetProfile()->IsOffTheRecord());
  ui_test_utils::NavigateToURL(&params);

  content::WebContents* web_contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(web_contents);
  ASSERT_TRUE(content::WaitForLoadStop(web_contents));
  EXPECT_EQ(url, web_contents->GetLastCommittedURL());

  const ContainersService* service = GetContainersService();
  ASSERT_TRUE(service);
  EXPECT_TRUE(service->GetRuntimeContainerById(kTestContainerId));

  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  EXPECT_TRUE(GetContainerFromPrefs(*prefs, kTestContainerId));
  mojom::ContainerPtr used_after_nav =
      GetLocallyUsedContainerFromPrefs(*prefs, kTestContainerId);
  ASSERT_TRUE(used_after_nav);
  EXPECT_EQ("ReadableName", used_after_nav->name);

  // Remove the container from the synced list.
  SetContainersToPrefs({}, *prefs);
  EXPECT_FALSE(GetContainerFromPrefs(*prefs, kTestContainerId));
  mojom::ContainerPtr used_after_removal =
      GetLocallyUsedContainerFromPrefs(*prefs, kTestContainerId);
  ASSERT_TRUE(used_after_removal);
  EXPECT_EQ("ReadableName", used_after_removal->name);
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest,
                       RuntimeContainerAvailableAfterSyncedRemovalRestart) {
  content::WebContents* web_contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(web_contents);
  ASSERT_TRUE(content::WaitForLoadStop(web_contents));

  content::NavigationEntry* entry =
      web_contents->GetController().GetLastCommittedEntry();
  ASSERT_TRUE(entry);
  auto storage_key = entry->GetStoragePartitionKeyToRestore();
  ASSERT_TRUE(storage_key.has_value())
      << "Restored navigation should expose container storage partition key";
  EXPECT_EQ(kContainersStoragePartitionDomain, storage_key->first);
  EXPECT_EQ(kTestContainerId, storage_key->second);

  content::StoragePartitionConfig frame_config =
      web_contents->GetPrimaryMainFrame()->GetStoragePartition()->GetConfig();
  EXPECT_EQ(kContainersStoragePartitionDomain, frame_config.partition_domain());
  EXPECT_EQ(kTestContainerId, frame_config.partition_name());

  const ContainersService* service = GetContainersService();
  ASSERT_TRUE(service);
  mojom::ContainerPtr runtime =
      service->GetRuntimeContainerById(storage_key->second);
  ASSERT_TRUE(runtime);
  EXPECT_EQ(kTestContainerId, runtime->id);
  EXPECT_EQ("ReadableName", runtime->name);
  EXPECT_EQ(mojom::Icon::kWork, runtime->icon);
  EXPECT_EQ(SK_ColorRED, runtime->background_color);
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest,
                       LinkNavigationInheritsContainerStoragePartition) {
  const GURL url("https://a.test/simple.html");

  // Navigate to base URL with a container
  NavigateParams params(browser(), url, ui::PAGE_TRANSITION_LINK);
  params.disposition = ui::mojom::WindowOpenDisposition::kNewForegroundTab;
  params.storage_partition_config = content::StoragePartitionConfig::Create(
      browser()->GetProfile(), kContainersStoragePartitionDomain,
      kTestContainerId, browser()->GetProfile()->IsOffTheRecord());
  ui_test_utils::NavigateToURL(&params);

  content::WebContents* container_web_contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(container_web_contents);

  EXPECT_TRUE(
      content::ExecJs(container_web_contents,
                      SetCookieJS("container_cookie", "container_value")));
  EXPECT_TRUE(
      content::ExecJs(container_web_contents,
                      SetLocalStorageJS("container_key", "container_value")));
  EXPECT_TRUE(
      content::ExecJs(container_web_contents,
                      SetSessionStorageJS("container_key", "container_value")));
  EXPECT_TRUE(
      content::ExecJs(container_web_contents,
                      SetIndexedDBJS("container_key", "container_value")));

  // Inject a link that opens in new tab
  std::string inject_new_tab_link_js = content::JsReplace(
      "const link = document.createElement('a');"
      "link.href = $1;"
      "link.textContent = 'New Tab Link';"
      "link.id = 'new-tab-link';"
      "link.target = '_blank';"
      "document.body.appendChild(link);"
      "link.click();",
      url);

  content::WebContentsAddedObserver new_tab_observer;
  EXPECT_TRUE(content::ExecJs(container_web_contents, inject_new_tab_link_js));
  content::WebContents* new_tab_contents = new_tab_observer.GetWebContents();
  ASSERT_TRUE(new_tab_contents);

  ASSERT_NE(new_tab_contents, container_web_contents);

  // Wait for the new tab to load
  EXPECT_TRUE(content::WaitForLoadStop(new_tab_contents));

  // Verify the new tab is on the correct URL
  EXPECT_EQ(url, new_tab_contents->GetLastCommittedURL());

  content::StoragePartition* storage_partition =
      new_tab_contents->GetPrimaryMainFrame()->GetStoragePartition();
  ASSERT_TRUE(storage_partition);
  EXPECT_EQ(kContainersStoragePartitionDomain,
            storage_partition->GetConfig().partition_domain());
  EXPECT_EQ(kTestContainerId, storage_partition->GetConfig().partition_name());

  // Verify the new tab has access to the same container storage partition
  content::EvalJsResult cookie_result =
      content::EvalJs(new_tab_contents, GetCookiesJS());
  EXPECT_TRUE(cookie_result.ExtractString().find(
                  "container_cookie=container_value") != std::string::npos);
  EXPECT_EQ(
      "container_value",
      content::EvalJs(new_tab_contents, GetLocalStorageJS("container_key")));
  EXPECT_EQ(
      base::Value(),
      content::EvalJs(new_tab_contents, GetSessionStorageJS("container_key")));
  EXPECT_EQ("container_value",
            content::EvalJs(new_tab_contents, GetIndexedDBJS("container_key")));

  // Verify that setting storage in the new tab affects the container
  EXPECT_TRUE(content::ExecJs(new_tab_contents,
                              SetCookieJS("new_tab_cookie", "new_tab_value")));
  EXPECT_TRUE(content::ExecJs(
      new_tab_contents, SetLocalStorageJS("new_tab_key", "new_tab_value")));
  EXPECT_TRUE(content::ExecJs(
      new_tab_contents, SetSessionStorageJS("new_tab_key", "new_tab_value")));
  EXPECT_TRUE(content::ExecJs(new_tab_contents,
                              SetIndexedDBJS("new_tab_key", "new_tab_value")));

  // Verify the original container tab can see the new storage
  cookie_result = content::EvalJs(container_web_contents, GetCookiesJS());
  EXPECT_TRUE(cookie_result.ExtractString().find(
                  "new_tab_cookie=new_tab_value") != std::string::npos);
  EXPECT_EQ("new_tab_value", content::EvalJs(container_web_contents,
                                             GetLocalStorageJS("new_tab_key")));
  EXPECT_EQ(base::Value(), content::EvalJs(container_web_contents,
                                           GetSessionStorageJS("new_tab_key")));
  EXPECT_EQ("new_tab_value", content::EvalJs(container_web_contents,
                                             GetIndexedDBJS("new_tab_key")));
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest, IsolateServiceWorkers) {
  const GURL url("https://a.test/containers/container_test.html");
  const GURL worker_url("https://a.test/containers/container_worker.js");
  const std::string scope = "https://a.test/containers/";

  // Navigate to URL without container
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  content::WebContents* web_contents_default =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(web_contents_default);

  // Register service worker in default storage partition
  EXPECT_TRUE(content::ExecJs(
      web_contents_default, RegisterServiceWorkerJS(worker_url.spec(), scope)));

  // Verify service worker is registered in default partition
  EXPECT_EQ("registered",
            content::EvalJs(web_contents_default,
                            CheckServiceWorkerRegisteredJS(scope)));

  // Verify we have exactly 1 service worker registration
  EXPECT_EQ(1, content::EvalJs(web_contents_default,
                               GetServiceWorkerRegistrationCountJS()));

  // Open a new tab with a different storage partition (container-a)
  NavigateParams params(browser(), url, ui::PAGE_TRANSITION_LINK);
  params.disposition = ui::mojom::WindowOpenDisposition::kNewForegroundTab;
  params.storage_partition_config = content::StoragePartitionConfig::Create(
      browser()->GetProfile(), kContainersStoragePartitionDomain, "container-a",
      browser()->GetProfile()->IsOffTheRecord());
  ui_test_utils::NavigateToURL(&params);

  content::WebContents* web_contents_container_a =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(web_contents_container_a);

  // Verify that the container doesn't see the service worker from default
  // partition
  EXPECT_EQ("not_registered",
            content::EvalJs(web_contents_container_a,
                            CheckServiceWorkerRegisteredJS(scope)));

  // Verify container has 0 service worker registrations
  EXPECT_EQ(0, content::EvalJs(web_contents_container_a,
                               GetServiceWorkerRegistrationCountJS()));

  // Register a different service worker in the container
  EXPECT_TRUE(
      content::ExecJs(web_contents_container_a,
                      RegisterServiceWorkerJS(worker_url.spec(), scope)));

  // Verify service worker is registered in container partition
  EXPECT_EQ("registered",
            content::EvalJs(web_contents_container_a,
                            CheckServiceWorkerRegisteredJS(scope)));

  // Verify container has exactly 1 service worker registration
  EXPECT_EQ(1, content::EvalJs(web_contents_container_a,
                               GetServiceWorkerRegistrationCountJS()));

  // Verify default partition still has its service worker
  EXPECT_EQ("registered",
            content::EvalJs(web_contents_default,
                            CheckServiceWorkerRegisteredJS(scope)));

  // Verify default partition still has exactly 1 service worker registration
  EXPECT_EQ(1, content::EvalJs(web_contents_default,
                               GetServiceWorkerRegistrationCountJS()));

  // Open another container (container-b)
  NavigateParams params_b(browser(), url, ui::PAGE_TRANSITION_LINK);
  params_b.disposition = ui::mojom::WindowOpenDisposition::kNewForegroundTab;
  params_b.storage_partition_config = content::StoragePartitionConfig::Create(
      browser()->GetProfile(), kContainersStoragePartitionDomain, "container-b",
      browser()->GetProfile()->IsOffTheRecord());
  ui_test_utils::NavigateToURL(&params_b);

  content::WebContents* web_contents_container_b =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(web_contents_container_b);

  // Verify that container_b doesn't see service workers from other partitions
  EXPECT_EQ("not_registered",
            content::EvalJs(web_contents_container_b,
                            CheckServiceWorkerRegisteredJS(scope)));

  // Verify container_b has 0 service worker registrations
  EXPECT_EQ(0, content::EvalJs(web_contents_container_b,
                               GetServiceWorkerRegistrationCountJS()));

  // Register service worker in container_b
  EXPECT_TRUE(
      content::ExecJs(web_contents_container_b,
                      RegisterServiceWorkerJS(worker_url.spec(), scope)));

  // Verify service worker is registered in container_b partition
  EXPECT_EQ("registered",
            content::EvalJs(web_contents_container_b,
                            CheckServiceWorkerRegisteredJS(scope)));

  // Verify container_b has exactly 1 service worker registration
  EXPECT_EQ(1, content::EvalJs(web_contents_container_b,
                               GetServiceWorkerRegistrationCountJS()));

  // Verify other partitions are unaffected
  EXPECT_EQ("registered",
            content::EvalJs(web_contents_default,
                            CheckServiceWorkerRegisteredJS(scope)));
  EXPECT_EQ(1, content::EvalJs(web_contents_default,
                               GetServiceWorkerRegistrationCountJS()));

  EXPECT_EQ("registered",
            content::EvalJs(web_contents_container_a,
                            CheckServiceWorkerRegisteredJS(scope)));
  EXPECT_EQ(1, content::EvalJs(web_contents_container_a,
                               GetServiceWorkerRegistrationCountJS()));

  // Test unregistering service worker in one container doesn't affect others
  EXPECT_TRUE(content::ExecJs(web_contents_container_a,
                              UnregisterAllServiceWorkersJS()));

  // Verify container_a no longer has service workers
  EXPECT_EQ("not_registered",
            content::EvalJs(web_contents_container_a,
                            CheckServiceWorkerRegisteredJS(scope)));
  EXPECT_EQ(0, content::EvalJs(web_contents_container_a,
                               GetServiceWorkerRegistrationCountJS()));

  // Verify other partitions still have their service workers
  EXPECT_EQ("registered",
            content::EvalJs(web_contents_default,
                            CheckServiceWorkerRegisteredJS(scope)));
  EXPECT_EQ(1, content::EvalJs(web_contents_default,
                               GetServiceWorkerRegistrationCountJS()));

  EXPECT_EQ("registered",
            content::EvalJs(web_contents_container_b,
                            CheckServiceWorkerRegisteredJS(scope)));
  EXPECT_EQ(1, content::EvalJs(web_contents_container_b,
                               GetServiceWorkerRegistrationCountJS()));
}

IN_PROC_BROWSER_TEST_F(
    ContainersBrowserTest,
    BackgroundFetchClickOpenWindowInheritsContainerStoragePartition) {
  const GURL url("https://a.test/containers/container_test.html");
  const GURL worker_url("https://a.test/containers/container_worker.js");
  const std::string scope = "https://a.test/containers/";
  const GURL expected_opened_url(
      "https://a.test/containers/container_test.html?from=bgfetch");

  // Seed default storage partition with cookies and localStorage.
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  content::WebContents* default_contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(default_contents);
  ASSERT_TRUE(content::ExecJs(default_contents,
                              SetCookieJS("default_cookie", "default_value")));
  ASSERT_TRUE(content::ExecJs(
      default_contents, SetLocalStorageJS("default_key", "default_value")));

  // Open a tab in a container and seed its isolated storage.
  NavigateParams params(browser(), url, ui::PAGE_TRANSITION_LINK);
  params.disposition = ui::mojom::WindowOpenDisposition::kNewForegroundTab;
  params.storage_partition_config = content::StoragePartitionConfig::Create(
      browser()->GetProfile(), kContainersStoragePartitionDomain,
      kTestContainerId, browser()->GetProfile()->IsOffTheRecord());
  ui_test_utils::NavigateToURL(&params);

  content::WebContents* container_contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(container_contents);
  ASSERT_NE(container_contents, default_contents);
  ASSERT_TRUE(content::ExecJs(
      container_contents, SetCookieJS("container_cookie", "container_value")));
  ASSERT_TRUE(
      content::ExecJs(container_contents,
                      SetLocalStorageJS("container_key", "container_value")));

  // Register the service worker inside the container.
  ASSERT_EQ("registered",
            content::EvalJs(container_contents,
                            RegisterServiceWorkerJS(worker_url.spec(), scope)));

  BackgroundFetchDelegateImpl* delegate =
      BackgroundFetchDelegateFactory::GetForProfile(browser()->GetProfile());
  ASSERT_TRUE(delegate);
  OfflineItemAddedWaiter item_waiter(delegate);

  // Start a Background Fetch from the container's service worker registration.
  ASSERT_EQ("container-bgfetch",
            content::EvalJs(container_contents,
                            "(async () => {"
                            "  const reg = await navigator.serviceWorker.ready;"
                            "  const bgFetch = await reg.backgroundFetch.fetch("
                            "      'container-bgfetch',"
                            "      ['/containers/container_test.html'],"
                            "      {title: 'Container Fetch'});"
                            "  return bgFetch.id;"
                            "})()"));

  offline_items_collection::ContentId item_id = item_waiter.Wait();

  // Clicking the download card dispatches backgroundfetchclick, where the
  // worker calls clients.openWindow().
  content::WebContentsAddedObserver new_tab_observer;
  delegate->OpenItem(
      offline_items_collection::OpenParams(
          offline_items_collection::LaunchLocation::DOWNLOAD_HOME),
      item_id);

  content::WebContents* opened_contents = new_tab_observer.GetWebContents();
  ASSERT_TRUE(opened_contents);
  ASSERT_TRUE(content::WaitForLoadStop(opened_contents));
  EXPECT_EQ(expected_opened_url, opened_contents->GetLastCommittedURL());

  // The opened tab must stay in the container's storage partition and must not
  // see default-partition cookies or localStorage.
  const content::StoragePartitionConfig opened_config =
      opened_contents->GetPrimaryMainFrame()
          ->GetStoragePartition()
          ->GetConfig();
  EXPECT_EQ(kContainersStoragePartitionDomain,
            opened_config.partition_domain());
  EXPECT_EQ(kTestContainerId, opened_config.partition_name());

  const std::string opened_cookies =
      content::EvalJs(opened_contents, GetCookiesJS()).ExtractString();
  EXPECT_NE(std::string::npos,
            opened_cookies.find("container_cookie=container_value"));
  EXPECT_EQ(std::string::npos,
            opened_cookies.find("default_cookie=default_value"));
  EXPECT_EQ(
      "container_value",
      content::EvalJs(opened_contents, GetLocalStorageJS("container_key")));
  EXPECT_EQ(base::Value(),
            content::EvalJs(opened_contents, GetLocalStorageJS("default_key")));
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest, OpenUrlInContainer) {
  const GURL url("https://a.test/simple.html");

  auto container = containers::mojom::Container::New();
  container->id = "test-container";
  container->name = "Test Container";
  container->icon = containers::mojom::Icon::kWork;
  container->background_color = SK_ColorBLUE;

  brave::OpenUrlInContainer(browser(), url, container);

  // Verify a new tab was created
  EXPECT_EQ(2, browser()->tab_strip_model()->count());

  // Get the newly created tab
  content::WebContents* web_contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(web_contents);

  // Verify it's the active tab
  EXPECT_EQ(1, browser()->tab_strip_model()->active_index());

  // Wait for navigation to complete
  EXPECT_TRUE(content::WaitForLoadStop(web_contents));

  // Verify the URL is correct
  EXPECT_EQ(url, web_contents->GetLastCommittedURL());

  // Verify the storage partition is correct
  content::StoragePartition* storage_partition =
      web_contents->GetPrimaryMainFrame()->GetStoragePartition();
  ASSERT_TRUE(storage_partition);

  content::StoragePartitionConfig expected_config =
      content::StoragePartitionConfig::Create(
          browser()->GetProfile(), kContainersStoragePartitionDomain,
          "test-container", browser()->GetProfile()->IsOffTheRecord());

  EXPECT_EQ(expected_config, storage_partition->GetConfig());

  // Set storage data in the container
  EXPECT_TRUE(
      content::ExecJs(web_contents, SetCookieJS("container_cookie", "value1")));
  EXPECT_TRUE(content::ExecJs(web_contents,
                              SetLocalStorageJS("container_key", "value1")));

  // Verify the storage data is accessible
  content::EvalJsResult cookie_result =
      content::EvalJs(web_contents, GetCookiesJS());
  EXPECT_TRUE(cookie_result.ExtractString().find("container_cookie=value1") !=
              std::string::npos);
  EXPECT_EQ("value1",
            content::EvalJs(web_contents, GetLocalStorageJS("container_key")));
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest,
                       OpenLinkInContainerSetsSecFetchSiteWithoutReferrer) {
  const GURL source_url("https://a.test/simple.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), source_url));

  const GURL dest_url("https://b.test/echoheader?Referer&Sec-Fetch-Site");

  auto container = containers::mojom::Container::New();
  container->id = "test-container";
  container->name = "Test Container";
  container->icon = containers::mojom::Icon::kWork;
  container->background_color = SK_ColorBLUE;

  content::ContextMenuParams params;
  params.frame_origin = url::Origin::Create(source_url);
  params.page_url = source_url;
  params.frame_url = source_url;
  params.link_url = dest_url;

  TestRenderViewContextMenu menu(*browser()
                                      ->tab_strip_model()
                                      ->GetActiveWebContents()
                                      ->GetPrimaryMainFrame(),
                                 params);

  content::TestNavigationObserver observer(dest_url);
  observer.StartWatchingNewWebContents();
  menu.OnContainerSelected(container);
  observer.Wait();

  content::WebContents* web_contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(web_contents);
  EXPECT_EQ(dest_url, web_contents->GetLastCommittedURL());

  const std::vector<std::string> echoed_headers =
      GetEchoedHeaders(web_contents);
  ASSERT_EQ(2u, echoed_headers.size());
  EXPECT_EQ("None", echoed_headers[0]);
  EXPECT_EQ("cross-site", echoed_headers[1]);

  content::StoragePartition* storage_partition =
      web_contents->GetPrimaryMainFrame()->GetStoragePartition();
  ASSERT_TRUE(storage_partition);
  content::StoragePartitionConfig expected_config =
      content::StoragePartitionConfig::Create(
          browser()->GetProfile(), kContainersStoragePartitionDomain,
          "test-container", browser()->GetProfile()->IsOffTheRecord());
  EXPECT_EQ(expected_config, storage_partition->GetConfig());
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest, TabTooltipShowsContainerName) {
  browser()->GetProfile()->GetPrefs()->SetInteger(
      brave_tabs::kTabHoverMode, brave_tabs::TabHoverMode::TOOLTIP);

  const GURL url("https://a.test/simple.html");

  auto container = containers::mojom::Container::New();
  container->id = "tooltip-container";
  container->name = "Tooltip Container";
  container->icon = containers::mojom::Icon::kWork;
  container->background_color = SK_ColorBLUE;

  // The tooltip name comes from the runtime container, which is only
  // populated once the container is known to the synced containers list.
  std::vector<containers::mojom::ContainerPtr> synced;
  synced.push_back(container->Clone());
  SetContainersToPrefs(synced, *browser()->GetProfile()->GetPrefs());

  brave::OpenUrlInContainer(browser(), url, container);
  content::WebContents* web_contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(web_contents);
  EXPECT_TRUE(content::WaitForLoadStop(web_contents));

  auto* browser_view =
      static_cast<BrowserView*>(BrowserWindow::FromBrowser(browser()));
  TabStrip* tab_strip = browser_view->horizontal_tab_strip_for_testing();
  ASSERT_TRUE(tab_strip);
  auto* brave_tab = views::AsViewClass<BraveTab>(
      tab_strip->tab_at(browser()->tab_strip_model()->active_index()));
  ASSERT_TRUE(brave_tab);

  const std::u16string tooltip =
      brave_tab->GetRenderedTooltipText(gfx::Point());
  EXPECT_NE(std::u16string::npos, tooltip.find(u"Tooltip Container"))
      << tooltip;
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest,
                       TabTooltipDoesNotShowContainerNameOutsideContainer) {
  browser()->GetProfile()->GetPrefs()->SetInteger(
      brave_tabs::kTabHoverMode, brave_tabs::TabHoverMode::TOOLTIP);

  const GURL url("https://a.test/simple.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));

  auto* browser_view =
      static_cast<BrowserView*>(BrowserWindow::FromBrowser(browser()));
  TabStrip* tab_strip = browser_view->horizontal_tab_strip_for_testing();
  ASSERT_TRUE(tab_strip);
  auto* brave_tab = views::AsViewClass<BraveTab>(
      tab_strip->tab_at(browser()->tab_strip_model()->active_index()));
  ASSERT_TRUE(brave_tab);

  const std::u16string tooltip =
      brave_tab->GetRenderedTooltipText(gfx::Point());
  EXPECT_EQ(
      std::u16string::npos,
      tooltip.find(l10n_util::GetStringUTF16(IDS_TOOLTIP_TAB_IN_CONTAINER)));
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest, HoverCardShowsContainerName) {
  ::test::TabHoverCardTestUtil tab_hover_card_test_util;  // Disables animation.
  browser()->GetProfile()->GetPrefs()->SetInteger(
      brave_tabs::kTabHoverMode, brave_tabs::TabHoverMode::CARD);

  const GURL url("https://a.test/simple.html");

  auto container = containers::mojom::Container::New();
  container->id = "hover-card-container";
  container->name = "Hover Card Container";
  container->icon = containers::mojom::Icon::kWork;
  container->background_color = SK_ColorBLUE;

  // The hover card name comes from the runtime container, which is only
  // populated once the container is known to the synced containers list.
  std::vector<containers::mojom::ContainerPtr> synced;
  synced.push_back(container->Clone());
  SetContainersToPrefs(synced, *browser()->GetProfile()->GetPrefs());

  brave::OpenUrlInContainer(browser(), url, container);
  content::WebContents* web_contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(web_contents);
  EXPECT_TRUE(content::WaitForLoadStop(web_contents));

  TabHoverCardBubbleView* hover_card =
      tab_hover_card_test_util.SimulateHoverTab(
          browser(), browser()->tab_strip_model()->active_index());
  ASSERT_TRUE(hover_card);

  views::LabelButton* container_label =
      hover_card->GetContainerLabelForTesting();
  ASSERT_TRUE(container_label);
  EXPECT_TRUE(container_label->GetVisible());
  EXPECT_EQ(u"Hover Card Container", container_label->GetText());
  EXPECT_TRUE(container_label->GetBackground());
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest,
                       HoverCardDoesNotShowContainerNameOutsideContainer) {
  ::test::TabHoverCardTestUtil tab_hover_card_test_util;  // Disables animation.
  browser()->GetProfile()->GetPrefs()->SetInteger(
      brave_tabs::kTabHoverMode, brave_tabs::TabHoverMode::CARD);

  const GURL url("https://a.test/simple.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));

  TabHoverCardBubbleView* hover_card =
      tab_hover_card_test_util.SimulateHoverTab(
          browser(), browser()->tab_strip_model()->active_index());
  ASSERT_TRUE(hover_card);

  views::LabelButton* container_label =
      hover_card->GetContainerLabelForTesting();
  ASSERT_TRUE(container_label);
  EXPECT_FALSE(container_label->GetVisible());
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest,
                       CreateTemporaryContainerAndOpenUrl) {
  const GURL url("https://a.test/simple.html");
  const auto before_containers =
      GetLocallyUsedContainersFromPrefs(*browser()->GetProfile()->GetPrefs());

  brave::CreateTemporaryContainerAndOpenUrl(browser(), url);

  EXPECT_EQ(2, browser()->tab_strip_model()->count());
  EXPECT_EQ(1, browser()->tab_strip_model()->active_index());

  content::WebContents* web_contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(web_contents);
  EXPECT_TRUE(content::WaitForLoadStop(web_contents));
  EXPECT_EQ(url, web_contents->GetLastCommittedURL());

  const auto after_containers =
      GetLocallyUsedContainersFromPrefs(*browser()->GetProfile()->GetPrefs());
  ASSERT_EQ(before_containers.size() + 1, after_containers.size());

  content::StoragePartition* storage_partition =
      web_contents->GetPrimaryMainFrame()->GetStoragePartition();
  ASSERT_TRUE(storage_partition);
  const std::string container_id =
      storage_partition->GetConfig().partition_name();
  EXPECT_EQ(kContainersStoragePartitionDomain,
            storage_partition->GetConfig().partition_domain());
  EXPECT_TRUE(IsTemporaryContainerId(container_id));

  mojom::ContainerPtr container = GetLocallyUsedContainerFromPrefs(
      *browser()->GetProfile()->GetPrefs(), container_id);
  ASSERT_TRUE(container);
  EXPECT_EQ(container_id, container->id);

  const ContainersService* service = GetContainersService();
  ASSERT_TRUE(service);
  mojom::ContainerPtr runtime_container =
      service->GetRuntimeContainerById(container_id);
  ASSERT_TRUE(runtime_container);
  EXPECT_EQ(container_id, runtime_container->id);

  content::NavigationEntry* entry =
      web_contents->GetController().GetLastCommittedEntry();
  ASSERT_TRUE(entry);
  auto storage_key = entry->GetStoragePartitionKeyToRestore();
  ASSERT_TRUE(storage_key.has_value());
  EXPECT_EQ(kContainersStoragePartitionDomain, storage_key->first);
  EXPECT_EQ(container_id, storage_key->second);
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest, OpenTabUrlsInContainer) {
  const GURL url("https://a.test/simple.html");

  // Navigate to URL in the default (non-container) tab
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  content::WebContents* original_web_contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(original_web_contents);

  // Set some storage data in the original tab
  EXPECT_TRUE(content::ExecJs(
      original_web_contents, SetCookieJS("original_cookie", "original_value")));
  EXPECT_TRUE(
      content::ExecJs(original_web_contents,
                      SetLocalStorageJS("original_key", "original_value")));

  // Get the tab handle
  tabs::TabInterface* tab_interface =
      browser()->tab_strip_model()->GetTabAtIndex(0);
  ASSERT_TRUE(tab_interface);
  tabs::TabHandle tab_handle = tab_interface->GetHandle();
  ASSERT_TRUE(tab_handle.Get());

  // Create a container
  auto container = containers::mojom::Container::New();
  container->id = "test-container-2";
  container->name = "Test Container 2";
  container->icon = containers::mojom::Icon::kPersonal;
  container->background_color = SK_ColorRED;

  brave::OpenTabUrlsInContainer(browser(), {tab_handle}, container);

  // Verify a new tab was created
  EXPECT_EQ(2, browser()->tab_strip_model()->count());

  // Get the newly created tab
  content::WebContents* container_web_contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(container_web_contents);

  // Verify it's not the same as the original
  EXPECT_NE(original_web_contents, container_web_contents);

  // Wait for navigation to complete
  EXPECT_TRUE(content::WaitForLoadStop(container_web_contents));

  // Verify the URL is correct
  EXPECT_EQ(url, container_web_contents->GetLastCommittedURL());

  // Verify the storage partition is correct
  content::StoragePartition* storage_partition =
      container_web_contents->GetPrimaryMainFrame()->GetStoragePartition();
  ASSERT_TRUE(storage_partition);

  content::StoragePartitionConfig expected_config =
      content::StoragePartitionConfig::Create(
          browser()->GetProfile(), kContainersStoragePartitionDomain,
          "test-container-2", browser()->GetProfile()->IsOffTheRecord());

  EXPECT_EQ(expected_config, storage_partition->GetConfig());

  // Verify that the container tab doesn't have access to the original tab's
  // storage
  content::EvalJsResult cookie_result =
      content::EvalJs(container_web_contents, GetCookiesJS());
  EXPECT_TRUE(cookie_result.ExtractString().find("original_cookie") ==
              std::string::npos);
  EXPECT_EQ(base::Value(), content::EvalJs(container_web_contents,
                                           GetLocalStorageJS("original_key")));

  // Set different storage data in the container tab
  EXPECT_TRUE(
      content::ExecJs(container_web_contents,
                      SetCookieJS("container_cookie", "container_value")));
  EXPECT_TRUE(
      content::ExecJs(container_web_contents,
                      SetLocalStorageJS("container_key", "container_value")));

  // Verify container has its own data
  cookie_result = content::EvalJs(container_web_contents, GetCookiesJS());
  EXPECT_TRUE(cookie_result.ExtractString().find(
                  "container_cookie=container_value") != std::string::npos);
  EXPECT_EQ("container_value",
            content::EvalJs(container_web_contents,
                            GetLocalStorageJS("container_key")));

  // Switch back to the original tab and verify its data is unchanged
  browser()->tab_strip_model()->ActivateTabAt(0);
  content::EvalJsResult original_cookie_result =
      content::EvalJs(original_web_contents, GetCookiesJS());
  EXPECT_TRUE(original_cookie_result.ExtractString().find(
                  "original_cookie=original_value") != std::string::npos);
  EXPECT_TRUE(original_cookie_result.ExtractString().find("container_cookie") ==
              std::string::npos);
  EXPECT_EQ("original_value",
            content::EvalJs(original_web_contents,
                            GetLocalStorageJS("original_key")));
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest,
                       OpenUrlInContainer_MultipleContainers) {
  const GURL url("https://a.test/simple.html");

  // Create first container
  auto container_a = containers::mojom::Container::New();
  container_a->id = "container-a";
  container_a->name = "Container A";
  container_a->icon = containers::mojom::Icon::kWork;
  container_a->background_color = SK_ColorBLUE;

  // Create second container
  auto container_b = containers::mojom::Container::New();
  container_b->id = "container-b";
  container_b->name = "Container B";
  container_b->icon = containers::mojom::Icon::kShopping;
  container_b->background_color = SK_ColorGREEN;

  // Synced but never opened; must not appear in used-partition enumeration.
  auto container_unused = containers::mojom::Container::New();
  container_unused->id = "container-unused";
  container_unused->name = "Container Unused";
  container_unused->icon = containers::mojom::Icon::kPersonal;
  container_unused->background_color = SK_ColorGRAY;

  std::vector<mojom::ContainerPtr> synced;
  synced.push_back(container_a.Clone());
  synced.push_back(container_b.Clone());
  synced.push_back(container_unused.Clone());
  SetContainersToPrefs(synced, *browser()->GetProfile()->GetPrefs());

  brave::OpenUrlInContainer(browser(), url, container_a);
  EXPECT_EQ(2, browser()->tab_strip_model()->count());

  content::WebContents* web_contents_a =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(web_contents_a);
  EXPECT_TRUE(content::WaitForLoadStop(web_contents_a));

  // Set storage in container A
  EXPECT_TRUE(
      content::ExecJs(web_contents_a, SetCookieJS("test_cookie", "value_a")));
  EXPECT_TRUE(content::ExecJs(web_contents_a,
                              SetLocalStorageJS("test_key", "value_a")));

  // Open URL in second container
  brave::OpenUrlInContainer(browser(), url, container_b);
  EXPECT_EQ(3, browser()->tab_strip_model()->count());

  content::WebContents* web_contents_b =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(web_contents_b);
  EXPECT_NE(web_contents_a, web_contents_b);
  EXPECT_TRUE(content::WaitForLoadStop(web_contents_b));

  // Verify container B doesn't have access to container A's storage
  content::EvalJsResult cookie_result_b =
      content::EvalJs(web_contents_b, GetCookiesJS());
  EXPECT_TRUE(cookie_result_b.ExtractString().find("test_cookie") ==
              std::string::npos);
  EXPECT_EQ(base::Value(),
            content::EvalJs(web_contents_b, GetLocalStorageJS("test_key")));

  // Set different storage in container B
  EXPECT_TRUE(
      content::ExecJs(web_contents_b, SetCookieJS("test_cookie", "value_b")));
  EXPECT_TRUE(content::ExecJs(web_contents_b,
                              SetLocalStorageJS("test_key", "value_b")));

  // Verify container B has its own data
  cookie_result_b = content::EvalJs(web_contents_b, GetCookiesJS());
  EXPECT_TRUE(cookie_result_b.ExtractString().find("test_cookie=value_b") !=
              std::string::npos);
  EXPECT_EQ("value_b",
            content::EvalJs(web_contents_b, GetLocalStorageJS("test_key")));

  // Verify container A still has its original data
  content::EvalJsResult cookie_result_a =
      content::EvalJs(web_contents_a, GetCookiesJS());
  EXPECT_TRUE(cookie_result_a.ExtractString().find("test_cookie=value_a") !=
              std::string::npos);
  EXPECT_EQ("value_a",
            content::EvalJs(web_contents_a, GetLocalStorageJS("test_key")));

  // Verify the storage partitions are different
  content::StoragePartitionConfig config_a =
      web_contents_a->GetPrimaryMainFrame()->GetStoragePartition()->GetConfig();
  content::StoragePartitionConfig config_b =
      web_contents_b->GetPrimaryMainFrame()->GetStoragePartition()->GetConfig();

  EXPECT_NE(config_a, config_b);
  EXPECT_EQ("container-a", config_a.partition_name());
  EXPECT_EQ("container-b", config_b.partition_name());

  // GetUsedContainerStoragePartitionConfigs reflects ContainersService used
  // ids only (opened containers), not every entry in the synced list.
  ExpectUsedContainerStoragePartitionConfigsMatch(
      {"container-a", "container-b"});
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest,
                       OpenUrlInContainer_SameContainerMultipleTabs) {
  const GURL url("https://a.test/simple.html");

  // Create a container
  auto container = containers::mojom::Container::New();
  container->id = "shared-container";
  container->name = "Shared Container";
  container->icon = containers::mojom::Icon::kSocial;
  container->background_color = SK_ColorYELLOW;

  brave::OpenUrlInContainer(browser(), url, container);
  EXPECT_EQ(2, browser()->tab_strip_model()->count());

  content::WebContents* web_contents_1 =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(web_contents_1);
  EXPECT_TRUE(content::WaitForLoadStop(web_contents_1));

  // Set storage in first tab
  EXPECT_TRUE(content::ExecJs(web_contents_1,
                              SetCookieJS("shared_cookie", "shared_value")));
  EXPECT_TRUE(content::ExecJs(web_contents_1,
                              SetLocalStorageJS("shared_key", "shared_value")));

  // Open the same URL in the same container again
  brave::OpenUrlInContainer(browser(), url, container);
  EXPECT_EQ(3, browser()->tab_strip_model()->count());

  content::WebContents* web_contents_2 =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(web_contents_2);
  EXPECT_NE(web_contents_1, web_contents_2);
  EXPECT_TRUE(content::WaitForLoadStop(web_contents_2));

  // Verify both tabs share the same storage partition
  content::StoragePartitionConfig config_1 =
      web_contents_1->GetPrimaryMainFrame()->GetStoragePartition()->GetConfig();
  content::StoragePartitionConfig config_2 =
      web_contents_2->GetPrimaryMainFrame()->GetStoragePartition()->GetConfig();

  EXPECT_EQ(config_1, config_2);
  EXPECT_EQ("shared-container", config_1.partition_name());

  // Verify second tab can access the cookie from first tab (same origin for
  // cookies)
  content::EvalJsResult cookie_result =
      content::EvalJs(web_contents_2, GetCookiesJS());
  EXPECT_TRUE(cookie_result.ExtractString().find(
                  "shared_cookie=shared_value") != std::string::npos);

  // Note: localStorage is origin-specific, so web_contents_2 (b.test) won't
  // have access to web_contents_1 (a.test) localStorage, even in the same
  // container
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest, ShouldShowTabAccent) {
  // ShouldShowLargeAccentIcon() depends on the tab's current width. Opening a
  // tab animates its bounds, and RunScheduledLayouts() only flushes a layout
  // pass without completing the in-progress bounds animation, so the width can
  // intermittently still be mid-animation when asserted. Disable rich
  // animations so tab bounds settle to their final values synchronously, as the
  // sibling accent-icon tests already do.
  auto animation_resetter = gfx::AnimationTestApi::SetRichAnimationRenderMode(
      gfx::Animation::RichAnimationRenderMode::FORCE_DISABLED);
  auto* tab_strip_model = browser()->tab_strip_model();
  auto* tab_strip = BrowserView::GetBrowserViewForBrowser(browser())
                        ->horizontal_tab_strip_for_testing();
  ASSERT_FALSE(tab_strip->ShouldPaintTabAccent(tab_strip->tab_at(0)));

  const GURL url("https://a.test/simple.html");

  // Create a container
  auto container = containers::mojom::Container::New();
  container->id = "shared-container";
  container->name = "Shared Container";
  container->icon = containers::mojom::Icon::kSocial;
  container->background_color = SK_ColorYELLOW;

  brave::OpenUrlInContainer(browser(), url, container);
  EXPECT_EQ(2, tab_strip_model->count());

  content::WebContents* contents_in_container =
      tab_strip_model->GetActiveWebContents();
  ASSERT_TRUE(contents_in_container);
  EXPECT_TRUE(content::WaitForLoadStop(contents_in_container));

  // The tab should show accent background
  auto* tab_in_container = static_cast<BraveTab*>(
      tab_strip->tab_at(tab_strip_model->active_index()));
  EXPECT_TRUE(tab_strip->ShouldPaintTabAccent(tab_in_container));

  // The standard tab should show large accent icon
  RunScheduledLayouts();
  EXPECT_TRUE(tab_in_container->ShouldShowLargeAccentIcon());

  // A pinned tab should not show large accent icon
  tab_strip_model->SetTabPinned(tab_strip_model->active_index(), true);
  EXPECT_FALSE(tab_in_container->ShouldShowLargeAccentIcon());

  // A small unpinned tab should not show large accent icon
  tab_strip_model->SetTabPinned(tab_strip_model->active_index(), false);
  RunScheduledLayouts();

  tab_in_container->SetBounds(0, 0, 30, 30);
  EXPECT_FALSE(tab_in_container->ShouldShowLargeAccentIcon());
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest, SmallAccentIconViewVisibility) {
  auto animation_resetter = gfx::AnimationTestApi::SetRichAnimationRenderMode(
      gfx::Animation::RichAnimationRenderMode::FORCE_DISABLED);
  auto* tab_strip_model = browser()->tab_strip_model();
  auto* tab_strip = BrowserView::GetBrowserViewForBrowser(browser())
                        ->horizontal_tab_strip_for_testing();

  const GURL url("https://a.test/simple.html");
  auto container = containers::mojom::Container::New();
  container->id = "accent-test-container";
  container->name = "Accent Test Container";
  container->icon = containers::mojom::Icon::kSocial;
  container->background_color = SK_ColorYELLOW;

  brave::OpenUrlInContainer(browser(), url, container);
  EXPECT_EQ(2, tab_strip_model->count());

  content::WebContents* contents_in_container =
      tab_strip_model->GetActiveWebContents();
  ASSERT_TRUE(contents_in_container);
  EXPECT_TRUE(content::WaitForLoadStop(contents_in_container));

  auto* tab_in_container = static_cast<BraveTab*>(
      tab_strip->tab_at(tab_strip_model->active_index()));
  ASSERT_TRUE(tab_strip->ShouldPaintTabAccent(tab_in_container));

  views::View* small_accent_view =
      tab_in_container->small_accent_icon_view_for_test();
  ASSERT_TRUE(small_accent_view);

  // When the tab shows the large accent icon, the small accent icon view
  // should be hidden.
  RunScheduledLayouts();
  EXPECT_TRUE(tab_in_container->ShouldShowLargeAccentIcon());
  EXPECT_FALSE(small_accent_view->GetVisible());

  // When the tab is pinned, it shows the small accent icon instead; the view
  // should become visible after layout.
  tab_strip_model->SetTabPinned(tab_strip_model->active_index(), true);
  RunScheduledLayouts();
  EXPECT_FALSE(tab_in_container->ShouldShowLargeAccentIcon());
  EXPECT_TRUE(small_accent_view->GetVisible());
}

#if BUILDFLAG(IS_MAC)
// On Mac CI, fullscreen mode is flaky and causes test failures.
#define MAYBE_SmallAccentIconViewNotLayeredInFullscreen \
  DISABLED_SmallAccentIconViewNotLayeredInFullscreen
#else
#define MAYBE_SmallAccentIconViewNotLayeredInFullscreen \
  SmallAccentIconViewNotLayeredInFullscreen
#endif

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest,
                       MAYBE_SmallAccentIconViewNotLayeredInFullscreen) {
  auto animation_resetter = gfx::AnimationTestApi::SetRichAnimationRenderMode(
      gfx::Animation::RichAnimationRenderMode::FORCE_DISABLED);
  auto* tab_strip_model = browser()->tab_strip_model();
  auto* tab_strip = BrowserView::GetBrowserViewForBrowser(browser())
                        ->horizontal_tab_strip_for_testing();

  const GURL url("https://a.test/simple.html");
  auto container = containers::mojom::Container::New();
  container->id = "accent-fullscreen-test-container";
  container->name = "Accent Fullscreen Test Container";
  container->icon = containers::mojom::Icon::kSocial;
  container->background_color = SK_ColorYELLOW;

  brave::OpenUrlInContainer(browser(), url, container);
  EXPECT_EQ(2, tab_strip_model->count());

  content::WebContents* contents_in_container =
      tab_strip_model->GetActiveWebContents();
  ASSERT_TRUE(contents_in_container);
  EXPECT_TRUE(content::WaitForLoadStop(contents_in_container));

  auto* tab_in_container = views::AsViewClass<BraveTab>(
      tab_strip->tab_at(tab_strip_model->active_index()));
  ASSERT_TRUE(tab_strip->ShouldPaintTabAccent(tab_in_container));

  tab_strip_model->SetTabPinned(tab_strip_model->active_index(), true);
  RunScheduledLayouts();

  views::View* small_accent_view =
      tab_in_container->small_accent_icon_view_for_test();
  ASSERT_TRUE(small_accent_view);
  EXPECT_TRUE(small_accent_view->GetVisible());
  EXPECT_FALSE(BrowserWindow::FromBrowser(browser())->IsFullscreen());
  EXPECT_TRUE(small_accent_view->layer());

  chrome::ToggleFullscreenMode(browser());
  ASSERT_TRUE(base::test::RunUntil(
      [&]() { return BrowserWindow::FromBrowser(browser())->IsFullscreen(); }));
  RunScheduledLayouts();

  EXPECT_TRUE(BrowserWindow::FromBrowser(browser())->IsFullscreen());
  EXPECT_TRUE(small_accent_view->GetVisible());
  EXPECT_FALSE(small_accent_view->layer());

  chrome::ToggleFullscreenMode(browser());
  ASSERT_TRUE(base::test::RunUntil([&]() {
    return !BrowserWindow::FromBrowser(browser())->IsFullscreen();
  }));
  RunScheduledLayouts();

  EXPECT_FALSE(BrowserWindow::FromBrowser(browser())->IsFullscreen());
  EXPECT_TRUE(small_accent_view->GetVisible());
  EXPECT_TRUE(small_accent_view->layer());
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest,
                       SmallAccentIconViewNotLayeredWhenScrollIsActive) {
  auto animation_resetter = gfx::AnimationTestApi::SetRichAnimationRenderMode(
      gfx::Animation::RichAnimationRenderMode::FORCE_DISABLED);
  auto* tab_strip_model = browser()->tab_strip_model();
  auto* tab_strip = BrowserView::GetBrowserViewForBrowser(browser())
                        ->horizontal_tab_strip_for_testing();

  // Add a tab in a container
  const GURL url("https://a.test/simple.html");
  auto container = containers::mojom::Container::New();
  container->id = "accent-scroll-test-container";
  container->name = "Accent Scroll Test Container";
  container->icon = containers::mojom::Icon::kSocial;
  container->background_color = SK_ColorYELLOW;
  brave::OpenUrlInContainer(browser(), url, container);
  EXPECT_EQ(2, tab_strip_model->count());

  auto* tab_in_container = views::AsViewClass<BraveTab>(
      tab_strip->tab_at(tab_strip_model->active_index()));
  ASSERT_TRUE(tab_strip->ShouldPaintTabAccent(tab_in_container));
  content::WebContents* contents_in_container =
      tab_strip_model->GetActiveWebContents();
  ASSERT_TRUE(contents_in_container);
  EXPECT_TRUE(content::WaitForLoadStop(contents_in_container));

  // By default, the small accent icon view should be visible and have a layer.
  views::View* small_accent_view =
      tab_in_container->small_accent_icon_view_for_test();
  EXPECT_TRUE(small_accent_view->layer());

  // When the tab strip is scrollable, the small accent icon view should not
  // have a layer.
  browser()->GetProfile()->GetPrefs()->SetBoolean(
      brave_tabs::kScrollableHorizontalTabStrip, true);
  views::test::RunScheduledLayout(tab_strip);
  EXPECT_FALSE(small_accent_view->layer());
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest,
                       PRE_ServiceWorkerPersistenceAcrossSessions) {
  const GURL url("https://a.test/containers/container_test.html");
  const GURL worker_url("https://a.test/containers/container_worker.js");
  const std::string scope = "https://a.test/containers/";

  // Navigate to the page with a container
  NavigateParams params(browser(), url, ui::PAGE_TRANSITION_LINK);
  params.disposition = ui::mojom::WindowOpenDisposition::kNewForegroundTab;
  params.storage_partition_config = content::StoragePartitionConfig::Create(
      browser()->GetProfile(), kContainersStoragePartitionDomain,
      kTestContainerId, browser()->GetProfile()->IsOffTheRecord());
  ui_test_utils::NavigateToURL(&params);

  content::WebContents* web_contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(web_contents);

  // Register service worker
  EXPECT_TRUE(content::ExecJs(
      web_contents, RegisterServiceWorkerJS(worker_url.spec(), scope)));

  // Verify service worker is registered
  EXPECT_EQ(
      "registered",
      content::EvalJs(web_contents, CheckServiceWorkerRegisteredJS(scope)));

  // Set some persistent storage data that the service worker might use
  EXPECT_TRUE(content::ExecJs(
      web_contents, SetLocalStorageJS("sw_data", "persistent_value")));
  EXPECT_TRUE(content::ExecJs(web_contents,
                              SetCookieJS("sw_cookie", "persistent_cookie")));
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest,
                       ServiceWorkerPersistenceAcrossSessions) {
  const GURL url("https://a.test/containers/container_test.html");
  const std::string scope = "https://a.test/containers/";

  // Navigate to the page with the same container
  NavigateParams params(browser(), url, ui::PAGE_TRANSITION_LINK);
  params.disposition = ui::mojom::WindowOpenDisposition::kNewForegroundTab;
  params.storage_partition_config = content::StoragePartitionConfig::Create(
      browser()->GetProfile(), kContainersStoragePartitionDomain,
      kTestContainerId, browser()->GetProfile()->IsOffTheRecord());
  ui_test_utils::NavigateToURL(&params);

  content::WebContents* web_contents_reloaded =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(web_contents_reloaded);

  // Verify service worker is still registered after browser restart
  EXPECT_EQ("registered",
            content::EvalJs(web_contents_reloaded,
                            CheckServiceWorkerRegisteredJS(scope)));

  // Verify persistent storage data is still available
  EXPECT_EQ("persistent_value", content::EvalJs(web_contents_reloaded,
                                                GetLocalStorageJS("sw_data")));

  content::EvalJsResult cookie_result =
      content::EvalJs(web_contents_reloaded, GetCookiesJS());
  EXPECT_TRUE(cookie_result.ExtractString().find(
                  "sw_cookie=persistent_cookie") != std::string::npos);
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest,
                       PartitionedStorageActionIconShownOrHiddenPerTab) {
  auto* tab_strip_model = browser()->tab_strip_model();
  ASSERT_EQ(1, tab_strip_model->count());

  page_actions::PageActionTestAccessor partitioned_storage_view(
      browser(), kActionShowPartitionedStorage);

  const GURL url("https://a.test/simple.html");

  // Tab 0: default (no container) -> icon should be hidden.
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));

  // Open a tab in a container -> icon should be visible on the active tab.
  auto container = containers::mojom::Container::New();
  container->id = "test-container";
  container->name = "Test Container";
  container->icon = containers::mojom::Icon::kSocial;
  container->background_color = SK_ColorYELLOW;

  brave::OpenUrlInContainer(browser(), url, container);
  EXPECT_EQ(2, tab_strip_model->count());
  EXPECT_TRUE(content::WaitForLoadStop(tab_strip_model->GetWebContentsAt(1)));

  EXPECT_TRUE(partitioned_storage_view.GetVisible())
      << "PartitionedStorage icon should be visible on container tab.";

  // Switch to tab 0 (default) -> icon should be hidden.
  tab_strip_model->ActivateTabAt(0);
  RunScheduledLayouts();
  EXPECT_FALSE(partitioned_storage_view.GetVisible());

  // Switch back to tab 1 (container) -> icon should be visible.
  tab_strip_model->ActivateTabAt(1);
  RunScheduledLayouts();
  EXPECT_TRUE(partitioned_storage_view.GetVisible());
}

IN_PROC_BROWSER_TEST_F(
    ContainersBrowserTest,
    PartitionedStoragePageActionRightClickSetsActionItemShowingBubble) {
  actions::ActionItem* const partitioned_storage_action =
      actions::ActionManager::Get().FindAction(
          kActionShowPartitionedStorage,
          BrowserActions::From(browser())->root_action_item());
  ASSERT_NE(nullptr, partitioned_storage_action);

  auto* const partitioned_storage_view =
      static_cast<page_actions::PageActionView*>(
          BrowserView::GetBrowserViewForBrowser(browser())
              ->toolbar_button_provider()
              ->GetPageActionViewInterface(kActionShowPartitionedStorage));
  ASSERT_NE(nullptr, partitioned_storage_view);

  const GURL url("https://a.test/simple.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));

  auto container = containers::mojom::Container::New();
  container->id = "test-container";
  container->name = "Test Container";
  container->icon = containers::mojom::Icon::kSocial;
  container->background_color = SK_ColorYELLOW;

  brave::OpenUrlInContainer(browser(), url, container);
  ASSERT_TRUE(content::WaitForLoadStop(
      browser()->tab_strip_model()->GetActiveWebContents()));
  RunScheduledLayouts();

  ASSERT_TRUE(partitioned_storage_view->GetVisible());
  ASSERT_FALSE(partitioned_storage_action->GetIsShowingBubble());

  const gfx::Point click_location =
      partitioned_storage_view->GetLocalBounds().CenterPoint();
  const ui::MouseEvent click_event(ui::EventType::kMousePressed, click_location,
                                   click_location, ui::EventTimeForNow(),
                                   ui::EF_RIGHT_MOUSE_BUTTON,
                                   ui::EF_RIGHT_MOUSE_BUTTON);
  views::test::ButtonTestApi(views::Button::AsButton(partitioned_storage_view))
      .NotifyClick(click_event);

  EXPECT_TRUE(base::test::RunUntil(
      [&]() { return partitioned_storage_action->GetIsShowingBubble(); }));

  if (views::MenuController* menu_controller =
          views::MenuController::GetActiveInstance()) {
    ui::KeyEvent escape_event(ui::EventType::kKeyPressed, ui::VKEY_ESCAPE,
                              ui::EF_NONE);
    menu_controller->OnWillDispatchKeyEvent(&escape_event);
  }
  EXPECT_TRUE(base::test::RunUntil(
      [&]() { return !partitioned_storage_action->GetIsShowingBubble(); }));
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest, GetStoragePartitionKeyToRestore) {
  const GURL url("https://a.test/simple.html");

  NavigateParams params(browser(), url, ui::PAGE_TRANSITION_LINK);
  params.disposition = ui::mojom::WindowOpenDisposition::kNewForegroundTab;
  params.storage_partition_config = content::StoragePartitionConfig::Create(
      browser()->GetProfile(), kContainersStoragePartitionDomain,
      kTestContainerId, browser()->GetProfile()->IsOffTheRecord());
  ui_test_utils::NavigateToURL(&params);

  content::WebContents* web_contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(web_contents);

  content::NavigationController& controller = web_contents->GetController();
  content::NavigationEntry* entry = controller.GetLastCommittedEntry();
  ASSERT_TRUE(entry);

  auto storage_key = entry->GetStoragePartitionKeyToRestore();
  ASSERT_TRUE(storage_key.has_value())
      << "NavigationEntry should have storage partition key";
  EXPECT_EQ(kContainersStoragePartitionDomain, storage_key->first);
  EXPECT_EQ(kTestContainerId, storage_key->second);
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest, HotRestoreClosedContainerTab) {
  const GURL url("https://a.test/simple.html");

  // Open container tab
  NavigateParams params(browser(), url, ui::PAGE_TRANSITION_LINK);
  params.disposition = ui::mojom::WindowOpenDisposition::kNewForegroundTab;
  params.storage_partition_config = content::StoragePartitionConfig::Create(
      browser()->GetProfile(), kContainersStoragePartitionDomain,
      kTestContainerId, browser()->GetProfile()->IsOffTheRecord());
  ui_test_utils::NavigateToURL(&params);

  content::WebContents* original_web_contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(original_web_contents);

  // Set unique storage data in the container
  EXPECT_TRUE(content::ExecJs(original_web_contents,
                              SetCookieJS("reopen_cookie", "reopen_value")));
  EXPECT_TRUE(content::ExecJs(original_web_contents,
                              SetLocalStorageJS("reopen_key", "reopen_value")));

  // Close the tab
  chrome::CloseTab(browser());

  // Reopen the closed tab. The tab data is kept in-memory in this scenario.
  ui_test_utils::TabAddedWaiter wait_for_new_tab(browser());
  chrome::RestoreTab(browser());
  wait_for_new_tab.Wait();

  content::WebContents* reopened_web_contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(reopened_web_contents);

  // Wait for navigation to complete
  EXPECT_TRUE(content::WaitForLoadStop(reopened_web_contents));

  // Verify URL is correct
  EXPECT_EQ(url, reopened_web_contents->GetLastCommittedURL());

  // Verify storage partition is restored correctly
  content::StoragePartitionConfig reopened_config =
      reopened_web_contents->GetPrimaryMainFrame()
          ->GetStoragePartition()
          ->GetConfig();
  EXPECT_EQ(kContainersStoragePartitionDomain,
            reopened_config.partition_domain());
  EXPECT_EQ(kTestContainerId, reopened_config.partition_name());

  // Verify storage data is still accessible
  content::EvalJsResult reopened_cookie_result =
      content::EvalJs(reopened_web_contents, GetCookiesJS());
  EXPECT_TRUE(reopened_cookie_result.ExtractString().find(
                  "reopen_cookie=reopen_value") != std::string::npos);
  EXPECT_EQ("reopen_value", content::EvalJs(reopened_web_contents,
                                            GetLocalStorageJS("reopen_key")));
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest,
                       HotRestoreClosedWebUIContainerTab) {
  const GURL url("https://a.test/simple.html");

  // Open a container tab.
  NavigateParams container_params(browser(), url, ui::PAGE_TRANSITION_LINK);
  container_params.disposition =
      ui::mojom::WindowOpenDisposition::kNewForegroundTab;
  container_params.storage_partition_config =
      content::StoragePartitionConfig::Create(
          browser()->GetProfile(), kContainersStoragePartitionDomain,
          kTestContainerId, browser()->GetProfile()->IsOffTheRecord());
  ui_test_utils::NavigateToURL(&container_params);

  content::WebContents* container_web_contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(container_web_contents);

  // Open a WebUI tab from it, inheriting the container's storage partition -
  // this mirrors opening "Site Settings" from a container tab's page info.
  const GURL webui_url(chrome::kChromeUIVersionURL);
  NavigateParams webui_params(browser(), webui_url, ui::PAGE_TRANSITION_LINK);
  webui_params.disposition =
      ui::mojom::WindowOpenDisposition::kNewForegroundTab;
  webui_params.source_site_instance =
      container_web_contents->GetPrimaryMainFrame()->GetSiteInstance();
  ui_test_utils::NavigateToURL(&webui_params);

  content::WebContents* webui_web_contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(webui_web_contents);
  ASSERT_TRUE(content::WaitForLoadStop(webui_web_contents));
  ASSERT_EQ(webui_url, webui_web_contents->GetLastCommittedURL());

  // Sanity check: the WebUI tab did inherit the container's partition, so the
  // restore below is actually exercising the container path.
  content::StoragePartitionConfig webui_config =
      webui_web_contents->GetPrimaryMainFrame()
          ->GetStoragePartition()
          ->GetConfig();
  ASSERT_EQ(kContainersStoragePartitionDomain, webui_config.partition_domain());
  ASSERT_EQ(kTestContainerId, webui_config.partition_name());

  // Close the WebUI tab and reopen it.
  chrome::CloseTab(browser());

  ui_test_utils::TabAddedWaiter wait_for_new_tab(browser());
  chrome::RestoreTab(browser());
  wait_for_new_tab.Wait();

  content::WebContents* reopened_web_contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(reopened_web_contents);
  EXPECT_TRUE(content::WaitForLoadStop(reopened_web_contents));
  EXPECT_EQ(webui_url, reopened_web_contents->GetLastCommittedURL());

  // The restored WebUI tab must still end up in the container's storage
  // partition, even though MaybeSetContainerSiteInstance() does not eagerly
  // assign it a SiteInstance the way it does for non-WebUI restores.
  content::StoragePartitionConfig reopened_config =
      reopened_web_contents->GetPrimaryMainFrame()
          ->GetStoragePartition()
          ->GetConfig();
  EXPECT_EQ(kContainersStoragePartitionDomain,
            reopened_config.partition_domain());
  EXPECT_EQ(kTestContainerId, reopened_config.partition_name());
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest,
                       PRE_CrossSiteNavigationPersistence) {
  const GURL url_a("https://a.test/simple.html");
  const GURL url_b("https://b.test/simple.html");

  // Open container tab on site A
  NavigateParams params(browser(), url_a, ui::PAGE_TRANSITION_LINK);
  params.disposition = ui::mojom::WindowOpenDisposition::kNewForegroundTab;
  params.storage_partition_config = content::StoragePartitionConfig::Create(
      browser()->GetProfile(), kContainersStoragePartitionDomain,
      kTestContainerId, browser()->GetProfile()->IsOffTheRecord());
  ui_test_utils::NavigateToURL(&params);

  content::WebContents* web_contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(web_contents);

  // Set storage on site A
  EXPECT_TRUE(
      content::ExecJs(web_contents, SetCookieJS("site_a_cookie", "value_a")));
  EXPECT_TRUE(content::ExecJs(web_contents,
                              SetLocalStorageJS("site_a_key", "value_a")));

  // Navigate to site B in the same tab
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url_b));

  // Verify we're in the same container
  content::StoragePartition* storage_partition =
      web_contents->GetPrimaryMainFrame()->GetStoragePartition();
  EXPECT_EQ(kTestContainerId, storage_partition->GetConfig().partition_name());

  // Set storage on site B
  EXPECT_TRUE(
      content::ExecJs(web_contents, SetCookieJS("site_b_cookie", "value_b")));
  EXPECT_TRUE(content::ExecJs(web_contents,
                              SetLocalStorageJS("site_b_key", "value_b")));

  // Verify site B storage
  content::EvalJsResult cookie_result =
      content::EvalJs(web_contents, GetCookiesJS());
  EXPECT_TRUE(cookie_result.ExtractString().find("site_b_cookie=value_b") !=
              std::string::npos);
  EXPECT_EQ("value_b",
            content::EvalJs(web_contents, GetLocalStorageJS("site_b_key")));
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest, CrossSiteNavigationPersistence) {
  const GURL url_b("https://b.test/simple.html");

  content::WebContents* web_contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(web_contents);

  // Verify we restored to site B (last committed URL)
  EXPECT_EQ(url_b, web_contents->GetLastCommittedURL());

  // Verify we're in the correct container
  content::StoragePartition* storage_partition =
      web_contents->GetPrimaryMainFrame()->GetStoragePartition();
  EXPECT_EQ(kContainersStoragePartitionDomain,
            storage_partition->GetConfig().partition_domain());
  EXPECT_EQ(kTestContainerId, storage_partition->GetConfig().partition_name());

  // Verify site B storage persisted
  content::EvalJsResult cookie_result =
      content::EvalJs(web_contents, GetCookiesJS());
  EXPECT_TRUE(cookie_result.ExtractString().find("site_b_cookie=value_b") !=
              std::string::npos);
  EXPECT_EQ("value_b",
            content::EvalJs(web_contents, GetLocalStorageJS("site_b_key")));

  // Navigate back to site A using browser back
  {
    content::TestNavigationObserver nav_observer(web_contents, 1);
    ASSERT_TRUE(content::ExecJs(web_contents, "window.history.back();"));
    nav_observer.Wait();
  }

  // Verify we're still in the same container
  storage_partition =
      web_contents->GetPrimaryMainFrame()->GetStoragePartition();
  EXPECT_EQ(kTestContainerId, storage_partition->GetConfig().partition_name());

  // Verify site A storage is still accessible
  cookie_result = content::EvalJs(web_contents, GetCookiesJS());
  EXPECT_TRUE(cookie_result.ExtractString().find("site_a_cookie=value_a") !=
              std::string::npos);
  EXPECT_EQ("value_a",
            content::EvalJs(web_contents, GetLocalStorageJS("site_a_key")));
}

// Test navigation history persistence within a container.
// Verifies that back/forward navigation works correctly after session restore.
IN_PROC_BROWSER_TEST_F(ContainersBrowserTest,
                       PRE_NavigationHistoryPersistence) {
  std::vector<GURL> urls = {
      GURL("https://a.test/simple.html"),
      GURL("https://a.test/ch.html"),
  };

  // Open first page in container
  NavigateParams params(browser(), urls[0], ui::PAGE_TRANSITION_LINK);
  params.disposition = ui::mojom::WindowOpenDisposition::kNewForegroundTab;
  params.storage_partition_config = content::StoragePartitionConfig::Create(
      browser()->GetProfile(), kContainersStoragePartitionDomain,
      kTestContainerId, browser()->GetProfile()->IsOffTheRecord());
  ui_test_utils::NavigateToURL(&params);

  content::WebContents* web_contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(web_contents);

  // Navigate to page 2
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), urls[1]));

  // Verify we're on page 2
  EXPECT_EQ(urls[1], web_contents->GetLastCommittedURL());

  // Verify navigation history
  content::NavigationController& controller = web_contents->GetController();
  EXPECT_EQ(2, controller.GetEntryCount());
  EXPECT_EQ(1, controller.GetCurrentEntryIndex());  // 0-indexed
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest, NavigationHistoryPersistence) {
  GURL url_page2("https://a.test/ch.html");
  GURL url_page1("https://a.test/simple.html");

  content::WebContents* web_contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(web_contents);

  // Verify we restored to page 2 (last committed)
  EXPECT_EQ(url_page2, web_contents->GetLastCommittedURL());

  // Verify we're in the correct container
  content::StoragePartition* storage_partition =
      web_contents->GetPrimaryMainFrame()->GetStoragePartition();
  EXPECT_EQ(kTestContainerId, storage_partition->GetConfig().partition_name());

  // Verify navigation history was restored
  content::NavigationController& controller = web_contents->GetController();
  EXPECT_EQ(2, controller.GetEntryCount());
  EXPECT_EQ(1, controller.GetCurrentEntryIndex());

  // Navigate back to page 1
  {
    content::TestNavigationObserver nav_observer(web_contents, 1);
    ASSERT_TRUE(content::ExecJs(web_contents, "window.history.back();"));
    nav_observer.Wait();
    EXPECT_EQ(url_page1, web_contents->GetLastCommittedURL());
  }

  // Verify still in same container
  storage_partition =
      web_contents->GetPrimaryMainFrame()->GetStoragePartition();
  EXPECT_EQ(kTestContainerId, storage_partition->GetConfig().partition_name());

  // Navigate forward
  {
    content::TestNavigationObserver nav_observer(web_contents, 1);
    ASSERT_TRUE(content::ExecJs(web_contents, "window.history.forward();"));
    nav_observer.Wait();
    EXPECT_EQ(url_page2, web_contents->GetLastCommittedURL());
  }

  // Verify still in same container
  storage_partition =
      web_contents->GetPrimaryMainFrame()->GetStoragePartition();
  EXPECT_EQ(kTestContainerId, storage_partition->GetConfig().partition_name());
}

// Test persistence of mixed container and non-container tabs.
// This ensures that session restore correctly handles a session with
// multiple tab types and doesn't mix up their storage partitions.
IN_PROC_BROWSER_TEST_F(ContainersBrowserTest, PRE_MixedTabsPersistence) {
  const GURL url("https://a.test/simple.html");

  // Tab 1: Default partition (already exists from browser startup)
  content::WebContents* default_tab1 =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  EXPECT_TRUE(
      content::ExecJs(default_tab1, SetCookieJS("default1", "value_d1")));
  EXPECT_TRUE(
      content::ExecJs(default_tab1, SetLocalStorageJS("default1", "value_d1")));

  // Tab 2: Container A
  NavigateParams params_a(browser(), url, ui::PAGE_TRANSITION_LINK);
  params_a.disposition = ui::mojom::WindowOpenDisposition::kNewForegroundTab;
  params_a.storage_partition_config = content::StoragePartitionConfig::Create(
      browser()->GetProfile(), kContainersStoragePartitionDomain, "container-a",
      browser()->GetProfile()->IsOffTheRecord());
  ui_test_utils::NavigateToURL(&params_a);
  content::WebContents* container_a_tab =
      browser()->tab_strip_model()->GetActiveWebContents();
  EXPECT_TRUE(
      content::ExecJs(container_a_tab, SetCookieJS("container_a", "value_a")));
  EXPECT_TRUE(content::ExecJs(container_a_tab,
                              SetLocalStorageJS("container_a", "value_a")));

  // Tab 3: Container B
  NavigateParams params_b(browser(), url, ui::PAGE_TRANSITION_LINK);
  params_b.disposition = ui::mojom::WindowOpenDisposition::kNewForegroundTab;
  params_b.storage_partition_config = content::StoragePartitionConfig::Create(
      browser()->GetProfile(), kContainersStoragePartitionDomain, "container-b",
      browser()->GetProfile()->IsOffTheRecord());
  ui_test_utils::NavigateToURL(&params_b);
  content::WebContents* container_b_tab =
      browser()->tab_strip_model()->GetActiveWebContents();
  EXPECT_TRUE(
      content::ExecJs(container_b_tab, SetCookieJS("container_b", "value_b")));
  EXPECT_TRUE(content::ExecJs(container_b_tab,
                              SetLocalStorageJS("container_b", "value_b")));

  // Tab 4: Another default partition tab
  NavigateParams params_d2(browser(), url, ui::PAGE_TRANSITION_LINK);
  params_d2.disposition = ui::mojom::WindowOpenDisposition::kNewForegroundTab;
  ui_test_utils::NavigateToURL(&params_d2);
  content::WebContents* default_tab2 =
      browser()->tab_strip_model()->GetActiveWebContents();
  EXPECT_TRUE(
      content::ExecJs(default_tab2, SetCookieJS("default2", "value_d2")));
  EXPECT_TRUE(
      content::ExecJs(default_tab2, SetLocalStorageJS("default2", "value_d2")));

  EXPECT_EQ(4, browser()->tab_strip_model()->count());
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest, MixedTabsPersistence) {
  // Verify all 4 tabs were restored
  EXPECT_EQ(4, browser()->tab_strip_model()->count());

  // Check each tab's storage partition and data
  for (int i = 0; i < 4; ++i) {
    content::WebContents* tab =
        browser()->tab_strip_model()->GetWebContentsAt(i);
    ASSERT_TRUE(tab);

    // Restored background tabs may not have loaded yet. Activate each tab to
    // trigger session restore's deferred loading, then wait for it to finish.
    browser()->tab_strip_model()->ActivateTabAt(i);
    ASSERT_TRUE(content::WaitForLoadStop(tab));

    content::StoragePartition* partition =
        tab->GetPrimaryMainFrame()->GetStoragePartition();
    ASSERT_TRUE(partition);

    content::EvalJsResult cookies = content::EvalJs(tab, GetCookiesJS());

    if (i == 0) {
      // Default tab 1
      EXPECT_TRUE(partition->GetConfig().is_default());
      EXPECT_TRUE(cookies.ExtractString().find("default1=value_d1") !=
                  std::string::npos);
      EXPECT_EQ("value_d1",
                content::EvalJs(tab, GetLocalStorageJS("default1")));
    } else if (i == 1) {
      // Container A
      EXPECT_EQ("container-a", partition->GetConfig().partition_name());
      EXPECT_TRUE(cookies.ExtractString().find("container_a=value_a") !=
                  std::string::npos);
      EXPECT_EQ("value_a",
                content::EvalJs(tab, GetLocalStorageJS("container_a")));
    } else if (i == 2) {
      // Container B
      EXPECT_EQ("container-b", partition->GetConfig().partition_name());
      EXPECT_TRUE(cookies.ExtractString().find("container_b=value_b") !=
                  std::string::npos);
      EXPECT_EQ("value_b",
                content::EvalJs(tab, GetLocalStorageJS("container_b")));
    } else if (i == 3) {
      // Default tab 2 - should share storage with tab 0
      EXPECT_TRUE(partition->GetConfig().is_default());
      // This tab can see cookies from both default tabs
      std::string cookie_str = cookies.ExtractString();
      EXPECT_TRUE(cookie_str.find("default1=value_d1") != std::string::npos);
      EXPECT_TRUE(cookie_str.find("default2=value_d2") != std::string::npos);
      // localStorage is origin-specific, so should have its own key
      EXPECT_EQ("value_d2",
                content::EvalJs(tab, GetLocalStorageJS("default2")));
    }
  }
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest,
                       PRE_RemovedContainerCleanupAfterRestore) {
  const GURL url("https://a.test/simple.html");
  std::vector<containers::mojom::ContainerPtr> synced;
  auto container = containers::mojom::Container::New(
      kTestContainerId, "Shopping", containers::mojom::Icon::kShopping,
      SK_ColorBLUE);
  synced.push_back(container.Clone());
  SetContainersToPrefs(synced, *browser()->GetProfile()->GetPrefs());

  brave::OpenUrlInContainer(browser(), url, container);
  content::WebContents* container_tab =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(container_tab);
  ASSERT_TRUE(content::WaitForLoadStop(container_tab));
  EXPECT_TRUE(
      content::ExecJs(container_tab, SetIndexedDBJS("cleanup", "value")));

  SetContainersToPrefs({}, *browser()->GetProfile()->GetPrefs());

  auto* service =
      ContainersServiceFactory::GetForProfile(browser()->GetProfile());
  ASSERT_TRUE(service);
  auto cached_container = service->GetRuntimeContainerById(kTestContainerId);
  ASSERT_TRUE(cached_container);
  EXPECT_EQ(cached_container->name, "Shopping");
  EXPECT_EQ(cached_container->icon, mojom::Icon::kShopping);
  EXPECT_EQ(cached_container->background_color, SK_ColorBLUE);

  chrome::CloseTab(browser());
  ASSERT_EQ(1, browser()->tab_strip_model()->count());

  EXPECT_TRUE(service->GetRuntimeContainerById(kTestContainerId));

  auto* tab_restore_service =
      TabRestoreServiceFactory::GetForProfile(browser()->GetProfile());
  ASSERT_TRUE(tab_restore_service);
  tab_restore_service->ClearEntries();

  EXPECT_FALSE(IsContainersStorageDirectoryEmpty());
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest,
                       RemovedContainerCleanupAfterRestore) {
  const GURL url("https://a.test/simple.html");
  auto container = containers::mojom::Container::New(
      kTestContainerId, "Shopping", containers::mojom::Icon::kShopping,
      SK_ColorBLUE);
  auto* service =
      ContainersServiceFactory::GetForProfile(browser()->GetProfile());
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !service->GetRuntimeContainerById(kTestContainerId); }));

  // The storage directory should be empty because the container was deleted.
  EXPECT_TRUE(IsContainersStorageDirectoryEmpty());

  brave::OpenUrlInContainer(browser(), url, container);
  content::WebContents* reopened_tab =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(reopened_tab);
  ASSERT_TRUE(content::WaitForLoadStop(reopened_tab));

  content::EvalJsResult cookie_result =
      content::EvalJs(reopened_tab, GetCookiesJS());
  EXPECT_TRUE(cookie_result.ExtractString().find("cleanup") ==
              std::string::npos);
  EXPECT_EQ(base::Value(),
            content::EvalJs(reopened_tab, GetLocalStorageJS("cleanup")));
  EXPECT_EQ(base::Value(),
            content::EvalJs(reopened_tab, GetIndexedDBJS("cleanup")));

  // The storage directory should not be empty because the container was
  // recreated.
  EXPECT_FALSE(IsContainersStorageDirectoryEmpty());
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest,
                       WebsiteFarblingRespectsContainerPartitions) {
  const GURL url("https://a.test/simple.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));

  auto get_farbled_navigator_plugins = [](content::WebContents* web_contents) {
    return content::EvalJs(web_contents, kFarblingPluginsStringScript)
        .ExtractString();
  };

  const std::string plugins_default = get_farbled_navigator_plugins(
      browser()->tab_strip_model()->GetActiveWebContents());

  const std::string plugins_container_a_tab1 =
      get_farbled_navigator_plugins(OpenUrlInContainerTab(url, "farbling-a"));
  const std::string plugins_container_b =
      get_farbled_navigator_plugins(OpenUrlInContainerTab(url, "farbling-b"));
  const std::string plugins_container_a_tab2 =
      get_farbled_navigator_plugins(OpenUrlInContainerTab(url, "farbling-a"));

  EXPECT_FALSE(plugins_default.empty());
  EXPECT_FALSE(plugins_container_a_tab1.empty());
  EXPECT_FALSE(plugins_container_b.empty());
  EXPECT_FALSE(plugins_container_a_tab2.empty());

  // Default partition vs container partitions.
  EXPECT_NE(plugins_default, plugins_container_a_tab1);
  EXPECT_NE(plugins_default, plugins_container_b);

  // Different container ids.
  EXPECT_NE(plugins_container_a_tab1, plugins_container_b);

  // Same container id across separate tabs.
  EXPECT_EQ(plugins_container_a_tab1, plugins_container_a_tab2);
}

// Test suite to verify behavior when containers feature is disabled after
// a session with container tabs.
class ContainersDisabledAfterRestoreBrowserTest : public ContainersBrowserTest {
 public:
  ContainersDisabledAfterRestoreBrowserTest() {
    const ::testing::TestInfo* test_info =
        ::testing::UnitTest::GetInstance()->current_test_info();
    std::string test_name = test_info->name();

    if (!test_name.starts_with("PRE_")) {
      feature_list_override_.InitAndDisableFeature(features::kContainers);
    }
  }

 protected:
  base::test::ScopedFeatureList feature_list_override_;
};

IN_PROC_BROWSER_TEST_F(ContainersDisabledAfterRestoreBrowserTest,
                       PRE_RestoreWithDefaultPartition) {
  const GURL url("https://a.test/simple.html");

  // Navigate to the page with a container storage partition
  NavigateParams params(browser(), url, ui::PAGE_TRANSITION_LINK);
  params.disposition = ui::mojom::WindowOpenDisposition::kNewForegroundTab;
  params.storage_partition_config = content::StoragePartitionConfig::Create(
      browser()->GetProfile(), kContainersStoragePartitionDomain,
      "test-container", browser()->GetProfile()->IsOffTheRecord());
  ui_test_utils::NavigateToURL(&params);

  content::WebContents* web_contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(web_contents);

  // Verify we're using a container storage partition
  content::StoragePartition* storage_partition =
      web_contents->GetPrimaryMainFrame()->GetStoragePartition();
  ASSERT_TRUE(storage_partition);

  EXPECT_EQ(storage_partition->GetConfig().partition_domain(),
            kContainersStoragePartitionDomain);
  EXPECT_EQ(storage_partition->GetConfig().partition_name(), "test-container");

  // Set some storage data in the container
  EXPECT_TRUE(content::ExecJs(web_contents,
                              SetCookieJS("test_cookie", "container_value")));
  EXPECT_TRUE(content::ExecJs(
      web_contents, SetLocalStorageJS("test_key", "container_value")));
}

IN_PROC_BROWSER_TEST_F(ContainersDisabledAfterRestoreBrowserTest,
                       RestoreWithDefaultPartition) {
  // At this point, containers feature is disabled, but we have a restored tab
  // that was previously in a container

  content::WebContents* web_contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(web_contents);

  // Verify the URL scheme has been changed to containers+<uuid>:...
  GURL current_url = web_contents->GetLastCommittedURL();
  std::string url_scheme = std::string(current_url.scheme());

  // The URL should have a scheme like "containers+<uuid>:https"
  EXPECT_TRUE(url_scheme.starts_with("containers+")) << url_scheme;

  // Verify the storage partition is now the default one, not a container
  // partition
  content::StoragePartition* storage_partition =
      web_contents->GetPrimaryMainFrame()->GetStoragePartition();
  ASSERT_TRUE(storage_partition);

  content::StoragePartitionConfig default_config =
      content::StoragePartitionConfig::CreateDefault(browser()->GetProfile());

  // The storage partition should be the default one
  EXPECT_EQ(default_config, storage_partition->GetConfig());
  EXPECT_TRUE(storage_partition->GetConfig().is_default());
  EXPECT_EQ("", storage_partition->GetConfig().partition_domain());
  EXPECT_EQ("", storage_partition->GetConfig().partition_name());

  // Verify the restored page behaves like about:blank - it's a valid page
  // but doesn't have access to storage and cookies from the container
  content::RenderFrameHost* main_frame = web_contents->GetPrimaryMainFrame();
  ASSERT_TRUE(main_frame);

  // The page is not an error document, but it's essentially blank
  EXPECT_FALSE(main_frame->IsErrorDocument());

  // Verify that JavaScript calls to access storage throw exceptions
  // (the page doesn't have a valid document context for storage APIs)
  content::EvalJsResult cookie_result =
      content::EvalJs(web_contents, GetCookiesJS());
  EXPECT_FALSE(cookie_result.is_ok())
      << "Expected JS exception when accessing cookies, but got: "
      << cookie_result;

  content::EvalJsResult local_storage_result =
      content::EvalJs(web_contents, GetLocalStorageJS("test_key"));
  EXPECT_FALSE(local_storage_result.is_ok())
      << "Expected JS exception when accessing localStorage, but got: "
      << local_storage_result;
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest,
                       ClearContainerStorageOnSiteDataClear) {
  const GURL url("https://a.test/containers/container_test.html");
  const GURL worker_url("https://a.test/containers/container_worker.js");
  const std::string scope = "https://a.test/containers/";

  const PartitionSiteData default_data = {"default_cookie", "default_value",
                                          "default_key", "default_value"};
  const PartitionSiteData container_data = {"container_cookie",
                                            "container_value", "container_key",
                                            "container_value"};

  std::vector<mojom::ContainerPtr> synced;
  synced.push_back(MakeContainer(kTestContainerId, "Test"));
  SetContainersToPrefs(synced, *browser()->GetProfile()->GetPrefs());

  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  content::WebContents* default_web_contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  SetPartitionSiteData(default_web_contents, default_data, worker_url, scope);
  ExpectPartitionSiteDataPresent(default_web_contents, default_data, scope);

  content::WebContents* container_web_contents =
      OpenUrlInContainerTab(url, kTestContainerId);
  SetPartitionSiteData(container_web_contents, container_data, worker_url,
                       scope);
  ExpectPartitionSiteDataPresent(container_web_contents, container_data, scope);

  RemoveSiteDataAndWait();

  // Nested container-partition removes are started asynchronously (same as
  // IWA).
  ExpectPartitionSiteDataClearedEventually(default_web_contents, default_data,
                                           scope);
  ExpectPartitionSiteDataClearedEventually(container_web_contents,
                                           container_data, scope);
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest,
                       ClearContainerStorageOnExitWhenDeleteCookiesOnExit) {
  const GURL url("https://a.test/containers/container_test.html");
  const GURL worker_url("https://a.test/containers/container_worker.js");
  const std::string scope = "https://a.test/containers/";

  const PartitionSiteData default_data = {"default_cookie", "default_value",
                                          "default_key", "default_value"};
  const PartitionSiteData container_data = {"container_cookie",
                                            "container_value", "container_key",
                                            "container_value"};

  std::vector<mojom::ContainerPtr> synced;
  synced.push_back(MakeContainer(kTestContainerId, "Test"));
  SetContainersToPrefs(synced, *browser()->GetProfile()->GetPrefs());

  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  content::WebContents* default_web_contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  SetPartitionSiteData(default_web_contents, default_data, worker_url, scope);
  ExpectPartitionSiteDataPresent(default_web_contents, default_data, scope);

  content::WebContents* container_web_contents =
      OpenUrlInContainerTab(url, kTestContainerId);
  SetPartitionSiteData(container_web_contents, container_data, worker_url,
                       scope);
  ExpectPartitionSiteDataPresent(container_web_contents, container_data, scope);

  browser()->GetProfile()->GetPrefs()->SetBoolean(
      browsing_data::prefs::kDeleteCookiesOnExit, true);

  // ClearOnExit() blocks shutdown until its removal tasks are done, so nothing
  // may be left in the remover's queue once it returns.
  content::BraveClearBrowsingData::ClearOnExit();
  EXPECT_EQ(0u, browser()
                    ->GetProfile()
                    ->GetBrowsingDataRemover()
                    ->GetPendingTaskCountForTesting());

  EXPECT_TRUE(
      IsPartitionSiteDataCleared(default_web_contents, default_data, scope));
  EXPECT_TRUE(IsPartitionSiteDataCleared(container_web_contents, container_data,
                                         scope));
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest,
                       NewTabPageInheritsStoragePartitionConfig) {
  const GURL new_tab_url(chrome::kChromeUINewTabURL);

  // Open a new tab page with a container storage partition config
  NavigateParams params(browser(), new_tab_url, ui::PAGE_TRANSITION_LINK);
  params.disposition = ui::mojom::WindowOpenDisposition::kNewForegroundTab;
  params.storage_partition_config = content::StoragePartitionConfig::Create(
      browser()->GetProfile(), kContainersStoragePartitionDomain,
      "test-container", browser()->GetProfile()->IsOffTheRecord());
  ui_test_utils::NavigateToURL(&params);

  content::WebContents* web_contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(web_contents);

  // Verify the storage partition config is set correctly
  content::StoragePartition* storage_partition =
      web_contents->GetPrimaryMainFrame()->GetStoragePartition();
  ASSERT_TRUE(storage_partition);

  content::StoragePartitionConfig expected_config =
      content::StoragePartitionConfig::Create(
          browser()->GetProfile(), kContainersStoragePartitionDomain,
          "test-container", browser()->GetProfile()->IsOffTheRecord());

  EXPECT_EQ(expected_config, storage_partition->GetConfig());
  EXPECT_EQ("test-container", storage_partition->GetConfig().partition_name());
  EXPECT_EQ(kContainersStoragePartitionDomain,
            storage_partition->GetConfig().partition_domain());
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest,
                       BraveNewTabButtonShowContextMenuForContainers) {
  std::vector<mojom::ContainerPtr> synced;
  synced.push_back(mojom::Container::New(kTestContainerId, "Test",
                                         mojom::Icon::kWork, SK_ColorRED));
  SetContainersToPrefs(synced, *browser()->GetProfile()->GetPrefs());
  ASSERT_TRUE(GetContainersService());
  BrowserView* const browser_view =
      BrowserView::GetBrowserViewForBrowser(browser());
  ASSERT_TRUE(browser_view);
  auto* horizontal_tab_strip_region =
      views::AsViewClass<HorizontalTabStripRegionView>(
          browser_view->tab_strip_view());
  ASSERT_TRUE(horizontal_tab_strip_region);
  auto* new_tab = views::AsViewClass<BraveNewTabButton>(
      horizontal_tab_strip_region->new_tab_button());
  ASSERT_TRUE(new_tab);

  // MenuRunner::RunMenuAt blocks until the menu closes; skip it for the test
  // and only assert that the containers menu path built model and runner.
  SetBraveNewTabButtonSkipContainersContextMenuRunForTesting(new_tab, true);
  new_tab->ShowContextMenuForViewImpl(new_tab, gfx::Point(0, 0),
                                      ui::mojom::MenuSourceType::kMouse);
  EXPECT_TRUE(BraveNewTabButtonHasPreparedContainersContextMenu(new_tab));

  // Repeating the same test in order to make it sure that there is no dangling
  // reference problems
  // https://github.com/brave/brave-core/pull/35529#issuecomment-4287880242
  new_tab->ShowContextMenuForViewImpl(new_tab, gfx::Point(0, 0),
                                      ui::mojom::MenuSourceType::kMouse);
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest, PerHostZoomSharedWithContainer) {
  const GURL url = https_server_.GetURL("a.test", "/simple.html");
  const std::string host(url.host());
  const double kZoomLevel = blink::ZoomFactorToZoomLevel(1.25);

  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  content::WebContents* default_wc =
      browser()->tab_strip_model()->GetActiveWebContents();
  content::HostZoomMap* host_zoom_map =
      content::HostZoomMap::GetForWebContents(default_wc);
  host_zoom_map->SetZoomLevelForHost(host, kZoomLevel);

  content::WebContents* container_wc =
      OpenUrlInContainerTab(url, "container-zoom-a");
  ASSERT_TRUE(IsContainersStoragePartition(container_wc->GetSiteInstance()
                                               ->GetSecurityPrincipal()
                                               .GetStoragePartitionConfig()));

  EXPECT_EQ(content::HostZoomMap::GetForWebContents(container_wc),
            content::HostZoomMap::GetForWebContents(default_wc));
  EXPECT_TRUE(blink::ZoomValuesEqual(
      content::HostZoomMap::GetZoomLevel(container_wc), kZoomLevel));
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest,
                       PerHostZoomSetInContainerAppliesToDefault) {
  const GURL url = https_server_.GetURL("a.test", "/simple.html");
  const std::string host(url.host());
  const double kZoomLevel = blink::ZoomFactorToZoomLevel(1.3);

  content::WebContents* container_wc =
      OpenUrlInContainerTab(url, "container-zoom-b");
  content::HostZoomMap::GetForWebContents(container_wc)
      ->SetZoomLevelForHost(host, kZoomLevel);

  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  content::WebContents* default_wc =
      browser()->tab_strip_model()->GetActiveWebContents();
  EXPECT_TRUE(blink::ZoomValuesEqual(
      content::HostZoomMap::GetZoomLevel(default_wc), kZoomLevel));
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest, DefaultZoomSharedWithContainer) {
  const GURL url = https_server_.GetURL("b.test", "/simple.html");
  const double kDefaultZoom = blink::ZoomFactorToZoomLevel(1.5);
  browser()->GetProfile()->GetZoomLevelPrefs()->SetDefaultZoomLevelPref(
      kDefaultZoom);

  content::WebContents* container_wc =
      OpenUrlInContainerTab(url, "container-default-zoom");
  EXPECT_TRUE(blink::ZoomValuesEqual(
      content::HostZoomMap::GetZoomLevel(container_wc), kDefaultZoom));
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest, ZoomSharedAcrossContainers) {
  const GURL url = https_server_.GetURL("a.test", "/simple.html");
  const double kZoomLevel = blink::ZoomFactorToZoomLevel(1.1);

  content::WebContents* container_a =
      OpenUrlInContainerTab(url, "container-zoom-c");
  content::HostZoomMap::GetForWebContents(container_a)
      ->SetZoomLevelForHost(std::string(url.host()), kZoomLevel);

  content::WebContents* container_b =
      OpenUrlInContainerTab(url, "container-zoom-d");
  EXPECT_EQ(content::HostZoomMap::GetForWebContents(container_a),
            content::HostZoomMap::GetForWebContents(container_b));
  EXPECT_TRUE(blink::ZoomValuesEqual(
      content::HostZoomMap::GetZoomLevel(container_b), kZoomLevel));
}

class BraveNewTabButtonContainersFeatureDisabledBrowserTest
    : public ContainersBrowserTest {
 public:
  BraveNewTabButtonContainersFeatureDisabledBrowserTest() {
    feature_list_override_.InitAndDisableFeature(features::kContainers);
  }

 protected:
  base::test::ScopedFeatureList feature_list_override_;
};

IN_PROC_BROWSER_TEST_F(
    BraveNewTabButtonContainersFeatureDisabledBrowserTest,
    BraveNewTabButtonShowContextMenuFallsBackWhenContainersDisabled) {
  BrowserView* const browser_view =
      BrowserView::GetBrowserViewForBrowser(browser());
  ASSERT_TRUE(browser_view);
  auto* horizontal_tab_strip_region =
      views::AsViewClass<HorizontalTabStripRegionView>(
          browser_view->tab_strip_view());
  ASSERT_TRUE(horizontal_tab_strip_region);
  auto* new_tab = views::AsViewClass<BraveNewTabButton>(
      horizontal_tab_strip_region->new_tab_button());
  ASSERT_TRUE(new_tab);

  // MenuRunner::RunMenuAt blocks until the menu closes; skip it for the test
  SetBraveNewTabButtonSkipContainersContextMenuRunForTesting(new_tab, true);
  new_tab->ShowContextMenuForViewImpl(new_tab, gfx::Point(0, 0),
                                      ui::mojom::MenuSourceType::kMouse);
  EXPECT_FALSE(BraveNewTabButtonHasPreparedContainersContextMenu(new_tab));
}

// Pinned tabs are restored from prefs on startup. Session restore must stay off
// so the container partition comes from pinned-tab encoding, not session data.
IN_PROC_BROWSER_TEST_F(ContainersBrowserTest,
                       PRE_PinnedTabRestorePreservesContainer) {
  Profile* profile = browser()->GetProfile();
  SessionStartupPref pref(SessionStartupPref::DEFAULT);
  SessionStartupPref::SetStartupPref(profile, pref);
  profile->GetPrefs()->SetInteger(prefs::kRestoreOnStartup,
                                  SessionStartupPref::kPrefValueNewTab);
  ExitTypeService::GetInstanceForProfile(profile)
      ->SetLastSessionExitTypeForTest(ExitType::kClean);

  std::vector<mojom::ContainerPtr> synced;
  synced.push_back(
      MakeContainer(kTestContainerId, "Work", mojom::Icon::kWork, SK_ColorRED));
  SetContainersToPrefs(synced, *browser()->GetProfile()->GetPrefs());

  const GURL url = https_server_.GetURL("a.test", "/simple.html");
  content::WebContents* web_contents =
      OpenUrlInContainerTab(url, kTestContainerId);
  ASSERT_TRUE(web_contents);
  ASSERT_TRUE(content::WaitForLoadStop(web_contents));
  EXPECT_TRUE(content::ExecJs(web_contents,
                              SetCookieJS("pinned_cookie", "pinned_value")));

  TabStripModel* tab_strip_model = browser()->tab_strip_model();
  const int container_tab_index =
      tab_strip_model->GetIndexOfWebContents(web_contents);
  ASSERT_NE(TabStripModel::kNoTab, container_tab_index);
  tab_strip_model->SetTabPinned(container_tab_index, true);

  PinnedTabCodec::WritePinnedTabs(browser()->GetProfile());

  StartupTabs pinned_tabs =
      PinnedTabCodec::ReadPinnedTabs(browser()->GetProfile());
  ASSERT_EQ(1u, pinned_tabs.size());
  ASSERT_TRUE(std::holds_alternative<ContainerId>(pinned_tabs[0].container));
  EXPECT_EQ(kTestContainerId,
            std::get<ContainerId>(pinned_tabs[0].container).value());
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest,
                       PinnedTabRestorePreservesContainer) {
  Profile* profile = browser()->GetProfile();
  SessionStartupPref pref = SessionStartupPref::GetStartupPref(profile);
  EXPECT_FALSE(pref.ShouldRestoreLastSession());

  TabStripModel* tab_strip_model = browser()->tab_strip_model();

  content::WebContents* pinned_web_contents = nullptr;
  EXPECT_TRUE(base::test::RunUntil([&]() {
    for (int i = 0; i < tab_strip_model->count(); ++i) {
      if (!tab_strip_model->IsTabPinned(i)) {
        continue;
      }
      pinned_web_contents = tab_strip_model->GetWebContentsAt(i);
      return true;
    }
    return false;
  }));
  ASSERT_TRUE(pinned_web_contents);

  const GURL expected_url = https_server_.GetURL("a.test", "/simple.html");
  tab_strip_model->ActivateTabAt(
      tab_strip_model->GetIndexOfWebContents(pinned_web_contents));
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), expected_url));
  pinned_web_contents = tab_strip_model->GetActiveWebContents();
  ASSERT_TRUE(pinned_web_contents);
  ASSERT_TRUE(content::WaitForLoadStop(pinned_web_contents));
  EXPECT_EQ(expected_url, pinned_web_contents->GetLastCommittedURL());

  content::StoragePartitionConfig config =
      pinned_web_contents->GetPrimaryMainFrame()
          ->GetStoragePartition()
          ->GetConfig();
  EXPECT_EQ(kContainersStoragePartitionDomain, config.partition_domain());
  EXPECT_EQ(kTestContainerId, config.partition_name());

  content::EvalJsResult cookies =
      content::EvalJs(pinned_web_contents, GetCookiesJS());
  ASSERT_TRUE(cookies.is_ok());
  EXPECT_NE(std::string::npos,
            cookies.ExtractString().find("pinned_cookie=pinned_value"));
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest,
                       NotificationPermissionNotSilentlyDeniedInContainerTab) {
  const GURL url = https_server_.GetURL("a.test", "/simple.html");
  content::WebContents* web_contents =
      OpenUrlInContainerTab(url, kTestContainerId);
  ASSERT_TRUE(web_contents);

  content::RenderFrameHost* main_frame = web_contents->GetPrimaryMainFrame();
  ASSERT_TRUE(main_frame);

  EXPECT_TRUE(containers::IsContainersStoragePartition(
      main_frame->GetStoragePartition()->GetConfig()));

  // Partition guard used to map this to DENIED ("denied"); expect ASK
  // ("default").
  EXPECT_EQ("default", content::EvalJs(main_frame, "Notification.permission"));

  permissions::PermissionRequestManager* manager =
      permissions::PermissionRequestManager::FromWebContents(web_contents);
  ASSERT_TRUE(manager);
  auto prompt_factory =
      std::make_unique<permissions::MockPermissionPromptFactory>(manager);
  prompt_factory->set_response_type(
      permissions::PermissionRequestManager::ACCEPT_ALL);

  EXPECT_EQ("granted",
            content::EvalJs(main_frame, "Notification.requestPermission()"));
  EXPECT_TRUE(prompt_factory->RequestTypeSeen(
      permissions::RequestType::kNotifications));
}

class ContainersCommandLineContainerBrowserTest : public ContainersBrowserTest {
 public:
  ContainersCommandLineContainerBrowserTest() = default;

  void SetUpDefaultCommandLine(base::CommandLine* command_line) override {
    ContainersBrowserTest::SetUpDefaultCommandLine(command_line);
    command_line->AppendSwitchASCII(switches::kContainer, "Work");
    command_line->AppendArg(
        https_server_.GetURL("a.test", "/simple.html").spec());
  }
};

// PRE_ stores the synced container list; the follow-up test launches with a URL
// and --container on the command line.
IN_PROC_BROWSER_TEST_F(ContainersCommandLineContainerBrowserTest,
                       PRE_CommandLineContainerSwitch) {
  Profile* profile = browser()->GetProfile();
  std::vector<mojom::ContainerPtr> synced;
  synced.push_back(
      MakeContainer(kTestContainerId, "Work", mojom::Icon::kWork, SK_ColorRED));
  SetContainersToPrefs(synced, *profile->GetPrefs());

  SessionStartupPref pref(SessionStartupPref::DEFAULT);
  SessionStartupPref::SetStartupPref(profile, pref);
  profile->GetPrefs()->SetInteger(prefs::kRestoreOnStartup,
                                  SessionStartupPref::kPrefValueNewTab);
}

IN_PROC_BROWSER_TEST_F(ContainersCommandLineContainerBrowserTest,
                       CommandLineContainerSwitch) {
  const GURL test_url = https_server_.GetURL("a.test", "/simple.html");
  TabStripModel* tab_strip_model = browser()->tab_strip_model();
  ASSERT_GE(tab_strip_model->count(), 1);

  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), test_url));
  content::WebContents* web_contents = tab_strip_model->GetActiveWebContents();
  ASSERT_TRUE(web_contents);
  ASSERT_TRUE(content::WaitForLoadStop(web_contents));
  EXPECT_EQ(test_url, web_contents->GetLastCommittedURL());

  content::StoragePartitionConfig config =
      web_contents->GetPrimaryMainFrame()->GetStoragePartition()->GetConfig();
  EXPECT_EQ(kContainersStoragePartitionDomain, config.partition_domain());
  EXPECT_EQ(kTestContainerId, config.partition_name());
}

class ContainersCommandLineTemporaryContainerBrowserTest
    : public ContainersBrowserTest {
 public:
  ContainersCommandLineTemporaryContainerBrowserTest() = default;

  void SetUpDefaultCommandLine(base::CommandLine* command_line) override {
    ContainersBrowserTest::SetUpDefaultCommandLine(command_line);
    command_line->AppendSwitch(switches::kTemporaryContainer);
    command_line->AppendArg(
        https_server_.GetURL("a.test", "/simple.html").spec());
    command_line->AppendArg(
        https_server_.GetURL("b.test", "/simple.html").spec());
  }
};

IN_PROC_BROWSER_TEST_F(ContainersCommandLineTemporaryContainerBrowserTest,
                       AllCommandLineTabsShareOneTemporaryContainer) {
  ASSERT_EQ(2, browser()->tab_strip_model()->count());

  const std::optional<std::string> first_partition_name =
      GetContainerPartitionNameOfTabAt(browser(), 0);
  ASSERT_TRUE(first_partition_name.has_value());
  EXPECT_TRUE(IsTemporaryContainerId(*first_partition_name))
      << *first_partition_name;

  // All URLs on a single command line share one temporary container.
  EXPECT_EQ(first_partition_name,
            GetContainerPartitionNameOfTabAt(browser(), 1));

  // The temporary container is persisted, so it can be shown in the UI and
  // restored like a container created from the UI.
  auto* containers_service =
      ContainersServiceFactory::GetForProfile(browser()->GetProfile());
  ASSERT_TRUE(containers_service);
  EXPECT_TRUE(
      containers_service->GetRuntimeContainerById(*first_partition_name))
      << *first_partition_name;
}

class ContainersCommandLineNamedTemporaryContainerBrowserTest
    : public ContainersBrowserTest {
 public:
  ContainersCommandLineNamedTemporaryContainerBrowserTest() = default;

  void SetUpDefaultCommandLine(base::CommandLine* command_line) override {
    ContainersBrowserTest::SetUpDefaultCommandLine(command_line);
    command_line->AppendSwitchASCII(switches::kContainer, kNamedContainerName);
    command_line->AppendSwitch(switches::kTemporaryContainer);
    command_line->AppendArg(
        https_server_.GetURL("a.test", "/simple.html").spec());
  }
};

// PRE_ stores a synced container with the same name the follow-up test passes
// to --container. Using a test-owned name rather than a default container keeps
// the test independent of localized strings.
IN_PROC_BROWSER_TEST_F(
    ContainersCommandLineNamedTemporaryContainerBrowserTest,
    PRE_ContainerSwitchNamesTemporaryContainerInsteadOfResolvingIt) {
  Profile* profile = browser()->GetProfile();
  std::vector<mojom::ContainerPtr> synced;
  synced.push_back(MakeContainer(kTestContainerId, kNamedContainerName,
                                 mojom::Icon::kWork, SK_ColorRED));
  SetContainersToPrefs(synced, *profile->GetPrefs());

  SessionStartupPref pref(SessionStartupPref::DEFAULT);
  SessionStartupPref::SetStartupPref(profile, pref);
  profile->GetPrefs()->SetInteger(prefs::kRestoreOnStartup,
                                  SessionStartupPref::kPrefValueNewTab);
}

// With --temporary-container, --container names the temporary container rather
// than selecting an existing one, so a synced container with the same name is
// left alone.
IN_PROC_BROWSER_TEST_F(
    ContainersCommandLineNamedTemporaryContainerBrowserTest,
    ContainerSwitchNamesTemporaryContainerInsteadOfResolvingIt) {
  ASSERT_EQ(1, browser()->tab_strip_model()->count());

  auto* containers_service =
      ContainersServiceFactory::GetForProfile(browser()->GetProfile());
  ASSERT_TRUE(containers_service);

  // Precondition: without --temporary-container the switch would have resolved
  // to this container, so the IsTemporaryContainerId/EXPECT_NE checks really do
  // exercise the naming behavior rather than passing because the name never
  // resolved.
  const std::optional<std::string> named_container_id =
      containers_service->GetContainerIdFromContainerSpecifier(
          ContainerName(kNamedContainerName));
  ASSERT_TRUE(named_container_id.has_value());
  ASSERT_EQ(kTestContainerId, *named_container_id);

  const std::optional<std::string> partition_name =
      GetContainerPartitionNameOfTabAt(browser(), 0);
  ASSERT_TRUE(partition_name.has_value());
  EXPECT_TRUE(IsTemporaryContainerId(*partition_name)) << *partition_name;
  EXPECT_NE(kTestContainerId, *partition_name);

  // The temporary container carries the name from the command line, so a later
  // launch with the same switches opens tabs in this same container.
  auto temporary_container =
      containers_service->GetRuntimeContainerById(*partition_name);
  ASSERT_TRUE(temporary_container);
  EXPECT_EQ(kNamedContainerName, temporary_container->name);
}

class ContainersCommandLineTemporaryContainerWithoutUrlsBrowserTest
    : public ContainersBrowserTest {
 public:
  ContainersCommandLineTemporaryContainerWithoutUrlsBrowserTest() = default;

  void SetUpDefaultCommandLine(base::CommandLine* command_line) override {
    ContainersBrowserTest::SetUpDefaultCommandLine(command_line);
    command_line->AppendSwitch(switches::kTemporaryContainer);
  }
};

// With no URLs to open there is nothing to isolate, so no temporary container
// should be created. ContainersCommandLineTemporaryContainerBrowserTest covers
// the positive case: the same switch with URLs does create one.
IN_PROC_BROWSER_TEST_F(
    ContainersCommandLineTemporaryContainerWithoutUrlsBrowserTest,
    NoTemporaryContainerCreated) {
  // The startup tab is in the default storage partition, not a container one.
  ASSERT_GE(browser()->tab_strip_model()->count(), 1);
  const std::optional<content::StoragePartitionConfig> config =
      GetStoragePartitionConfigOfTabAt(browser(), 0);
  ASSERT_TRUE(config.has_value());
  EXPECT_NE(kContainersStoragePartitionDomain, config->partition_domain());

  const std::vector<mojom::ContainerPtr> locally_used_containers =
      GetLocallyUsedContainersFromPrefs(*browser()->GetProfile()->GetPrefs());
  const auto temporary_container = std::ranges::find_if(
      locally_used_containers, [](const mojom::ContainerPtr& container) {
        return IsTemporaryContainerId(container->id);
      });
  // The streamed message is only evaluated when the check fails, which is
  // exactly when the iterator is dereferenceable.
  EXPECT_TRUE(temporary_container == locally_used_containers.end())
      << "Unexpected temporary container: " << (*temporary_container)->id;
}

// Device grants are stored per profile and origin, so they would leak between
// storage partitions. WebHID therefore stays unavailable in containers, as
// upstream refuses it for any non-default partition (WebUSB and Web Serial
// are blocked the same way).
IN_PROC_BROWSER_TEST_F(ContainersBrowserTest, HidUnavailableInContainer) {
  const GURL url("https://a.test/simple.html");
  content::HidDelegate* hid_delegate =
      content::GetContentClientForTesting()->browser()->GetHidDelegate();
  ASSERT_TRUE(hid_delegate);

  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  EXPECT_TRUE(hid_delegate->IsHidAllowedForFrame(browser()
                                                     ->tab_strip_model()
                                                     ->GetActiveWebContents()
                                                     ->GetPrimaryMainFrame()));

  content::WebContents* container_tab =
      OpenUrlInContainerTab(url, kTestContainerId);
  EXPECT_FALSE(
      hid_delegate->IsHidAllowedForFrame(container_tab->GetPrimaryMainFrame()));
}

// Test opening a link in split view where source and destination tabs have
// different containers - destination should inherit source container
IN_PROC_BROWSER_TEST_F(ContainersBrowserTest,
                       OpenLinkInSplitViewDifferentContainer) {
  // Opening split view from a tab without container should still work correctly
  chrome::NewSplitTab(browser(), split_tabs::SplitTabLayout::kSideBySide,
                      split_tabs::SplitTabCreatedSource::kLinkClick);
  auto config = GetStoragePartitionConfigOfTabAt(browser(), 1);
  ASSERT_TRUE(config.has_value());
  EXPECT_TRUE(config->partition_name().empty());
  auto* model = browser()->tab_strip_model();
  model->delegate()->CloseTab(model->GetTabAtIndex(1),
                              CloseTabSource::kFromMouse, base::DoNothing());

  // Open tab A in container A
  OpenUrlInContainerTab(GURL("https://a.test/simple.html"), "container-a");
  ASSERT_EQ(2, model->count());

  // Open tab B in container B
  OpenUrlInContainerTab(GURL("https://a.test/simple.html"), "container-b");
  ASSERT_EQ(3, model->count());

  // Verify both tabs have different containers
  auto config_a = GetStoragePartitionConfigOfTabAt(browser(), 1);
  auto config_b = GetStoragePartitionConfigOfTabAt(browser(), 2);
  ASSERT_TRUE(config_a.has_value());
  ASSERT_TRUE(config_b.has_value());
  EXPECT_EQ("container-a", config_a->partition_name());
  EXPECT_EQ("container-b", config_b->partition_name());

  // Activate tab A (in container A)
  model->ActivateTabAt(1, TabStripUserGestureDetails(
                              TabStripUserGestureDetails::GestureType::kOther));
  ASSERT_TRUE(model->GetActiveTab());

  // Open split view from tab A
  chrome::NewSplitTab(browser(), split_tabs::SplitTabLayout::kSideBySide,
                      split_tabs::SplitTabCreatedSource::kLinkClick);

  // Verify split view was created
  ASSERT_EQ(4, model->count());
  EXPECT_TRUE(model->GetActiveTab()->IsSplit());

  // Check the active tab's container after split
  // The newly created destination tab should inherit from source container
  int active_index = model->active_index();
  auto active_config =
      GetStoragePartitionConfigOfTabAt(browser(), active_index);
  ASSERT_TRUE(active_config.has_value());
  EXPECT_EQ("container-a", active_config->partition_name());

  // Open split view from tab b
  model->ActivateTabAt(3);
  chrome::NewSplitTab(browser(), split_tabs::SplitTabLayout::kSideBySide,
                      split_tabs::SplitTabCreatedSource::kLinkClick);

  // Verify split view was created
  ASSERT_EQ(5, model->count());
  EXPECT_TRUE(model->GetActiveTab()->IsSplit());

  // Check the active tab's container after split
  active_index = model->active_index();
  active_config = GetStoragePartitionConfigOfTabAt(browser(), active_index);
  ASSERT_TRUE(active_config.has_value());
  EXPECT_EQ("container-b", active_config->partition_name());
}

// Installing a web app with OS integration requires a blocking registration to
// be alive for the duration of the test, hence the dedicated fixture.
class ContainersPwaBrowserTest : public ContainersBrowserTest {
 protected:
  // Launches an installed PWA from the command line and returns the storage
  // partition config of the resulting app WebContents, or std::nullopt on
  // failure. `command_line` carries the container switches under test.
  std::optional<content::StoragePartitionConfig>
  LaunchPwaFromCommandLineAndGetStoragePartitionConfig(
      Profile* profile,
      const webapps::AppId& app_id,
      const base::CommandLine& command_line) {
    web_app::WebAppProvider* provider =
        web_app::WebAppProvider::GetForLocalAppsUnchecked(profile);
    if (!provider) {
      ADD_FAILURE() << "No WebAppProvider for profile";
      return std::nullopt;
    }

    base::test::TestFuture<base::WeakPtr<BrowserWindowInterface>,
                           base::WeakPtr<content::WebContents>,
                           apps::LaunchContainer>
        future;
    provider->scheduler().LaunchAppFromCommandLine(
        app_id, command_line, base::FilePath(),
        /*protocol_handler_launch_url=*/std::nullopt,
        /*file_launch_url=*/std::nullopt, /*launch_files=*/{},
        future.GetCallback());

    content::WebContents* web_contents = future.Get<1>().get();
    if (!web_contents) {
      ADD_FAILURE() << "PWA launch produced no WebContents";
      return std::nullopt;
    }
    if (!content::WaitForLoadStop(web_contents)) {
      ADD_FAILURE() << "PWA WebContents failed to load";
      return std::nullopt;
    }
    return web_contents->GetPrimaryMainFrame()
        ->GetStoragePartition()
        ->GetConfig();
  }

 private:
  web_app::OsIntegrationTestOverrideBlockingRegistration faked_os_integration_;
};

// A named --container on its own resolves an existing container, isolating the
// launched PWA into that container's storage partition.
IN_PROC_BROWSER_TEST_F(ContainersPwaBrowserTest, LaunchPwaInNamedContainer) {
  std::vector<mojom::ContainerPtr> synced;
  synced.push_back(
      MakeContainer(kTestContainerId, "Work", mojom::Icon::kWork, SK_ColorRED));
  SetContainersToPrefs(synced, *browser()->GetProfile()->GetPrefs());

  const webapps::AppId app_id = web_app::test::InstallDummyWebApp(
      browser()->GetProfile(), "Container PWA",
      https_server_.GetURL("a.test", "/simple.html"));

  base::CommandLine command_line(base::CommandLine::NO_PROGRAM);
  command_line.AppendSwitchASCII(switches::kContainer, "Work");

  const std::optional<content::StoragePartitionConfig> config =
      LaunchPwaFromCommandLineAndGetStoragePartitionConfig(
          browser()->GetProfile(), app_id, command_line);
  ASSERT_TRUE(config.has_value());
  EXPECT_EQ(kContainersStoragePartitionDomain, config->partition_domain());
  EXPECT_EQ(kTestContainerId, config->partition_name());
}

// --temporary-container launches the PWA in a freshly created temporary
// container's storage partition.
IN_PROC_BROWSER_TEST_F(ContainersPwaBrowserTest,
                       LaunchPwaInTemporaryContainer) {
  const webapps::AppId app_id = web_app::test::InstallDummyWebApp(
      browser()->GetProfile(), "Temporary Container PWA",
      https_server_.GetURL("a.test", "/simple.html"));

  base::CommandLine command_line(base::CommandLine::NO_PROGRAM);
  command_line.AppendSwitch(switches::kTemporaryContainer);

  const std::optional<content::StoragePartitionConfig> config =
      LaunchPwaFromCommandLineAndGetStoragePartitionConfig(
          browser()->GetProfile(), app_id, command_line);
  ASSERT_TRUE(config.has_value());
  EXPECT_EQ(kContainersStoragePartitionDomain, config->partition_domain());
  EXPECT_TRUE(IsTemporaryContainerId(config->partition_name()));
}

// Without either switch, a command line PWA launch stays in the default
// (non-container) storage partition.
IN_PROC_BROWSER_TEST_F(ContainersPwaBrowserTest, LaunchPwaWithoutContainer) {
  const webapps::AppId app_id = web_app::test::InstallDummyWebApp(
      browser()->GetProfile(), "Plain PWA",
      https_server_.GetURL("a.test", "/simple.html"));

  const std::optional<content::StoragePartitionConfig> config =
      LaunchPwaFromCommandLineAndGetStoragePartitionConfig(
          browser()->GetProfile(), app_id,
          base::CommandLine(base::CommandLine::NO_PROGRAM));
  ASSERT_TRUE(config.has_value());
  EXPECT_NE(kContainersStoragePartitionDomain, config->partition_domain());
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest,
                       NewTabTarget_OpensBlankNewTabInContainer) {
  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  std::vector<mojom::ContainerPtr> synced;
  synced.push_back(
      MakeContainer(kTestContainerId, "Work", mojom::Icon::kWork, SK_ColorRED));
  SetContainersToPrefs(synced, *prefs);
  SetNewTabTargetToPrefs(mojom::NewTabTarget::NewContainerId(kTestContainerId),
                         *prefs);

  // Ctrl+T.
  content::WebContents& new_tab =
      chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  ASSERT_TRUE(content::WaitForLoadStop(&new_tab));
  EXPECT_EQ(kTestContainerId, GetContainerIdForWebContents(&new_tab));
  EXPECT_EQ(&new_tab, browser()->tab_strip_model()->GetActiveWebContents());

  // The same delegate path with a real URL is left to upstream.
  const GURL url = https_server_.GetURL("a.test", "/simple.html");
  browser()->tab_strip_model()->delegate()->AddTabAt(url, -1, true,
                                                     std::nullopt, false);
  content::WebContents* url_tab =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_NE(url_tab, &new_tab);
  ASSERT_TRUE(content::WaitForLoadStop(url_tab));
  EXPECT_EQ(url, url_tab->GetLastCommittedURL());
  EXPECT_TRUE(GetContainerIdForWebContents(url_tab).empty());
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest,
                       NewTabTarget_TemporaryContainerPerNewTab) {
  SetNewTabTargetToPrefs(mojom::NewTabTarget::NewTemporaryContainer(true),
                         *browser()->GetProfile()->GetPrefs());

  content::WebContents& first =
      chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  ASSERT_TRUE(content::WaitForLoadStop(&first));
  content::WebContents& second =
      chrome::NewTab(browser(), NewTabTypes::kNewTabButton);
  ASSERT_TRUE(content::WaitForLoadStop(&second));

  const std::string first_id = GetContainerIdForWebContents(&first);
  const std::string second_id = GetContainerIdForWebContents(&second);
  EXPECT_TRUE(IsTemporaryContainerId(first_id));
  EXPECT_TRUE(IsTemporaryContainerId(second_id));
  EXPECT_NE(first_id, second_id);

  auto* service =
      ContainersServiceFactory::GetForProfile(browser()->GetProfile());
  ASSERT_TRUE(service);
  const auto used_ids = service->GetUsedContainerIds();
  EXPECT_NE(std::ranges::find(used_ids, first_id), used_ids.end());
  EXPECT_NE(std::ranges::find(used_ids, second_id), used_ids.end());
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest,
                       NewTabTarget_UnsetOpensWithoutContainer) {
  content::WebContents& new_tab =
      chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  ASSERT_TRUE(content::WaitForLoadStop(&new_tab));
  EXPECT_TRUE(GetContainerIdForWebContents(&new_tab).empty());
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest,
                       NewTabTarget_IgnoredWhenContainersDisabled) {
  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  std::vector<mojom::ContainerPtr> synced;
  synced.push_back(
      MakeContainer(kTestContainerId, "Work", mojom::Icon::kWork, SK_ColorRED));
  SetContainersToPrefs(synced, *prefs);
  SetNewTabTargetToPrefs(mojom::NewTabTarget::NewContainerId(kTestContainerId),
                         *prefs);
  SetContainersEnabled(false, prefs);

  content::WebContents& new_tab =
      chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  ASSERT_TRUE(content::WaitForLoadStop(&new_tab));
  EXPECT_TRUE(GetContainerIdForWebContents(&new_tab).empty());
}

IN_PROC_BROWSER_TEST_F(ContainersBrowserTest,
                       NewTabTarget_AskEachTime_NewTabButtonShowsMenu) {
  BrowserView* const browser_view =
      BrowserView::GetBrowserViewForBrowser(browser());
  ASSERT_TRUE(browser_view);
  auto* horizontal_tab_strip_region =
      views::AsViewClass<HorizontalTabStripRegionView>(
          browser_view->tab_strip_view());
  ASSERT_TRUE(horizontal_tab_strip_region);
  auto* new_tab = views::AsViewClass<BraveNewTabButton>(
      horizontal_tab_strip_region->new_tab_button());
  ASSERT_TRUE(new_tab);
  SetBraveNewTabButtonSkipContainersContextMenuRunForTesting(new_tab, true);

  const ui::MouseEvent click(ui::EventType::kMousePressed, gfx::PointF(),
                             gfx::PointF(), ui::EventTimeForNow(),
                             ui::EF_LEFT_MOUSE_BUTTON, 0);

  // Without the setting a click still opens a tab through the upstream
  // callback.
  const int tab_count = browser()->tab_strip_model()->count();
  views::test::ButtonTestApi(new_tab).NotifyClick(click);
  EXPECT_EQ(tab_count + 1, browser()->tab_strip_model()->count());
  EXPECT_FALSE(BraveNewTabButtonHasPreparedContainersContextMenu(new_tab));

  // With "ask every time" a click prepares the container menu instead.
  SetNewTabTargetToPrefs(mojom::NewTabTarget::NewAskEachTime(true),
                         *browser()->GetProfile()->GetPrefs());
  views::test::ButtonTestApi(new_tab).NotifyClick(click);
  EXPECT_EQ(tab_count + 1, browser()->tab_strip_model()->count());
  EXPECT_TRUE(BraveNewTabButtonHasPreparedContainersContextMenu(new_tab));

  // The keyboard shortcut is unaffected: a plain tab, no container.
  content::WebContents& shortcut_tab =
      chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  ASSERT_TRUE(content::WaitForLoadStop(&shortcut_tab));
  EXPECT_TRUE(GetContainerIdForWebContents(&shortcut_tab).empty());
}

}  // namespace containers
