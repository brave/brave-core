/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "brave/components/permissions/permission_lifetime_manager.h"

#include <memory>
#include <optional>

#include "base/command_line.h"
#include "base/functional/callback_helpers.h"
#include "base/json/json_file_value_serializer.h"
#include "base/notreached.h"
#include "base/path_service.h"
#include "base/run_loop.h"
#include "base/strings/string_util.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/scoped_mock_time_message_loop_task_runner.h"
#include "base/test/test_future.h"
#include "base/test/test_mock_time_task_runner.h"
#include "base/time/time.h"
#include "brave/browser/ephemeral_storage/ephemeral_storage_service_factory.h"
#include "brave/browser/permissions/mock_permission_lifetime_prompt_factory.h"
#include "brave/browser/permissions/permission_lifetime_manager_factory.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/ephemeral_storage/ephemeral_storage_service.h"
#include "brave/components/permissions/permission_lifetime_pref_names.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/permissions/permission_manager_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/chrome_paths.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "components/permissions/features.h"
#include "components/permissions/permission_manager.h"
#include "components/permissions/request_type.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/permission_controller_delegate.h"
#include "content/public/browser/permission_descriptor_util.h"
#include "content/public/browser/permission_request_description.h"
#include "content/public/browser/permission_result.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/content_mock_cert_verifier.h"
#include "net/base/features.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "services/device/public/cpp/test/scoped_geolocation_overrider.h"
#include "third_party/blink/public/mojom/permissions/permission.mojom.h"
#include "ui/base/mojom/window_open_disposition.mojom.h"
#include "url/gurl.h"
#include "url/origin.h"

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
#include "base/notreached.h"
#include "brave/components/brave_wallet/browser/brave_wallet_utils.h"
#include "brave/components/brave_wallet/browser/permission_utils.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "brave/components/brave_wallet/common/common_utils.h"
#include "brave/components/permissions/contexts/brave_wallet_permission_context.h"
#endif

using testing::_;

#define CONTENT_SETTING_TYPE_STRING(type) #type

namespace permissions {

namespace {
struct TestCase {
  const char* address;
  ContentSettingsType type;
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
  std::optional<brave_wallet::mojom::CoinType> coin;
#endif
};

constexpr TestCase kTestCases[] = {
    {nullptr, ContentSettingsType::GEOLOCATION},
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
    {"0xaf5Ad1E10926C0Ee4af4eDAC61DD60E853753f8A",
     ContentSettingsType::BRAVE_ETHEREUM, brave_wallet::mojom::CoinType::ETH},
    {"BrG44HdsEhzapvs8bEqzvkq4egwevS3fRE6ze2ENo6S8",
     ContentSettingsType::BRAVE_SOLANA, brave_wallet::mojom::CoinType::SOL},
    {nullptr, ContentSettingsType::BRAVE_CARDANO,
     brave_wallet::mojom::CoinType::ADA}
#endif
};

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
brave_wallet::mojom::AccountIdPtr MakeTestAccountId(const TestCase& test_case) {
  switch (*test_case.coin) {
    case brave_wallet::mojom::CoinType::ETH:
      return brave_wallet::MakeAccountId(
          brave_wallet::mojom::CoinType::ETH,
          brave_wallet::mojom::KeyringId::kDefault,
          brave_wallet::mojom::AccountKind::kDerived, test_case.address);
    case brave_wallet::mojom::CoinType::SOL:
      return brave_wallet::MakeAccountId(
          brave_wallet::mojom::CoinType::SOL,
          brave_wallet::mojom::KeyringId::kSolana,
          brave_wallet::mojom::AccountKind::kDerived, test_case.address);
    case brave_wallet::mojom::CoinType::ADA:
      return brave_wallet::MakeIndexBasedAccountId(
          brave_wallet::mojom::CoinType::ADA,
          brave_wallet::mojom::KeyringId::kCardanoMainnet,
          brave_wallet::mojom::AccountKind::kDerived, 0);
    default:
      NOTREACHED();
  }
}
#endif  // BUILDFLAG(ENABLE_BRAVE_WALLET)

constexpr char kPreTestDataFileName[] = "pre_test_data";

std::string GetContentSettingTypeString(ContentSettingsType type) {
  std::string type_string;
  switch (type) {
#define TYPE_CASE(TYPE)  \
  case TYPE:             \
    type_string = #TYPE; \
    break;

    TYPE_CASE(ContentSettingsType::GEOLOCATION)
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
    TYPE_CASE(ContentSettingsType::BRAVE_ETHEREUM)
    TYPE_CASE(ContentSettingsType::BRAVE_SOLANA)
    TYPE_CASE(ContentSettingsType::BRAVE_CARDANO)
#endif

#undef TYPE_CASE
    default:
      NOTREACHED();
  }

  return type_string;
}

}  // namespace

class PermissionLifetimeManagerBrowserTest : public InProcessBrowserTest {
 public:
  PermissionLifetimeManagerBrowserTest()
      : https_server_(net::EmbeddedTestServer::TYPE_HTTPS) {}

  ~PermissionLifetimeManagerBrowserTest() override = default;

  void SetUpCommandLine(base::CommandLine* command_line) override {
    InProcessBrowserTest::SetUpCommandLine(command_line);
    mock_cert_verifier_.SetUpCommandLine(command_line);
  }

  void SetUpInProcessBrowserTestFixture() override {
    InProcessBrowserTest::SetUpInProcessBrowserTestFixture();
    mock_cert_verifier_.SetUpInProcessBrowserTestFixture();
  }

  void TearDownInProcessBrowserTestFixture() override {
    InProcessBrowserTest::TearDownInProcessBrowserTestFixture();
    mock_cert_verifier_.TearDownInProcessBrowserTestFixture();
  }

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    mock_cert_verifier_.mock_cert_verifier()->set_default_result(net::OK);
    PermissionRequestManager* manager = GetPermissionRequestManager();
    prompt_factory_ =
        std::make_unique<MockPermissionLifetimePromptFactory>(manager);

    host_resolver()->AddRule("*", "127.0.0.1");
    https_server()->ServeFilesFromSourceDirectory(GetChromeTestDataDir());
    ASSERT_TRUE(https_server()->Start());
  }

  void TearDownOnMainThread() override { prompt_factory_.reset(); }

  net::EmbeddedTestServer* https_server() { return &https_server_; }

  PermissionRequestManager* GetPermissionRequestManager() {
    return PermissionRequestManager::FromWebContents(
        browser()->tab_strip_model()->GetActiveWebContents());
  }

  PermissionManager* permission_manager() {
    return PermissionManagerFactory::GetForProfile(browser()->GetProfile());
  }

  HostContentSettingsMap* host_content_settings_map() {
    return HostContentSettingsMapFactory::GetForProfile(
        active_web_contents()->GetBrowserContext());
  }

  PermissionLifetimeManager* permission_lifetime_manager() {
    return PermissionLifetimeManagerFactory::GetForProfile(
        active_web_contents()->GetBrowserContext());
  }

  const base::WallClockTimer& permission_lifetime_timer() {
    return *permission_lifetime_manager()->expiration_timer_;
  }

  content::WebContents* active_web_contents() {
    return browser()->tab_strip_model()->GetActiveWebContents();
  }

  content::RenderFrameHost* GetActiveMainFrame() {
    return active_web_contents()->GetPrimaryMainFrame();
  }

  void ReadPreTestData() {
    base::ScopedAllowBlockingForTesting allow_blocking;
    base::FilePath user_data_dir;
    base::PathService::Get(chrome::DIR_USER_DATA, &user_data_dir);
    JSONFileValueDeserializer deserializer(
        user_data_dir.AppendASCII(kPreTestDataFileName));
    auto value = deserializer.Deserialize(nullptr, nullptr);
    ASSERT_TRUE(value);
    ASSERT_TRUE(value->is_dict());
    pre_test_data_ = std::move(value->GetDict());
  }

  void WritePreTestData() {
    base::ScopedAllowBlockingForTesting allow_blocking;
    base::FilePath user_data_dir;
    base::PathService::Get(chrome::DIR_USER_DATA, &user_data_dir);
    JSONFileValueSerializer serializer(
        user_data_dir.AppendASCII(kPreTestDataFileName));
    ASSERT_TRUE(serializer.Serialize(pre_test_data_));
  }

  const base::DictValue& GetExpirationsPrefValue() {
    return browser()->GetProfile()->GetPrefs()->GetDict(
        prefs::kPermissionLifetimeExpirations);
  }

  size_t WaitForCleanupAfterKeepAlive() {
    return EphemeralStorageServiceFactory::GetInstance()
        ->GetForContext(browser()->GetProfile())
        ->FireCleanupTimersForTesting();
  }

  GURL RequestPermission(const TestCase& entry, const GURL& url) {
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
    if (entry.coin) {
      auto last_committed_origin =
          url::Origin::Create(active_web_contents()->GetLastCommittedURL());

      auto account_id = MakeTestAccountId(entry);
      std::vector<brave_wallet::mojom::AccountIdPtr> accounts;
      accounts.push_back(account_id.Clone());

      BraveWalletPermissionContext::RequestWalletPermissions(
          accounts, url::Origin::Create(url),
          active_web_contents()->GetPrimaryMainFrame(), base::DoNothing());

      auto sub_request_origin =
          brave_wallet::GetSubRequestOrigin(last_committed_origin, account_id);
      EXPECT_TRUE(sub_request_origin);
      return sub_request_origin->GetURL();
    }
#endif
    content::ExecuteScriptAsync(
        GetActiveMainFrame(),
        "navigator.geolocation.getCurrentPosition(function(){});");
    return url;
  }

  // Requests geolocation the way an embedded <geolocation> element does.
  std::vector<content::PermissionResult> RequestEmbeddedGeolocation() {
    content::PermissionRequestDescription description(
        content::PermissionDescriptorUtil::
            CreatePermissionDescriptorForPermissionType(
                blink::PermissionType::GEOLOCATION),
        /*user_gesture=*/true);
    description.embedded_permission_request_descriptor =
        blink::mojom::EmbeddedPermissionRequestDescriptor::New();
    base::test::TestFuture<const std::vector<content::PermissionResult>&>
        future;
    content::PermissionControllerDelegate* delegate = permission_manager();
    delegate->RequestPermissionsFromCurrentDocument(
        GetActiveMainFrame(), description, future.GetCallback());
    return future.Get();
  }

 protected:
  // Prevents the real system location provider from being started when the
  // geolocation permission is granted.
  device::ScopedGeolocationOverrider geolocation_overrider_{0, 0};
  content::ContentMockCertVerifier mock_cert_verifier_;
  net::test_server::EmbeddedTestServer https_server_;
  std::unique_ptr<MockPermissionLifetimePromptFactory> prompt_factory_;
  base::DictValue pre_test_data_;
};

IN_PROC_BROWSER_TEST_F(PermissionLifetimeManagerBrowserTest, ExpirationSmoke) {
  const GURL& url = https_server()->GetURL("/empty.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  prompt_factory_->set_response_type(
      PermissionRequestManager::AutoResponseType::ACCEPT_ALL);
  int show_count = 0;
  for (const auto& entry : kTestCases) {
    SCOPED_TRACE(GetContentSettingTypeString(entry.type));
    ++show_count;
    base::RunLoop run_loop;
    std::unique_ptr<base::ScopedMockTimeMessageLoopTaskRunner>
        scoped_mock_time_task_runner;
    EXPECT_CALL(*prompt_factory_, OnPermissionPromptCreated(_))
        .WillOnce([&](MockPermissionLifetimePrompt* prompt) {
          run_loop.Quit();
          prompt->delegate()->Requests()[0]->SetLifetime(base::Seconds(30));
          scoped_mock_time_task_runner =
              std::make_unique<base::ScopedMockTimeMessageLoopTaskRunner>();
        });
    GURL target_url = RequestPermission(entry, url);
    run_loop.Run();

    EXPECT_EQ(show_count, prompt_factory_->show_count());
    EXPECT_TRUE(permission_lifetime_timer().IsRunning());
    EXPECT_FALSE(GetExpirationsPrefValue().empty());

    EXPECT_EQ(host_content_settings_map()->GetContentSetting(
                  target_url, target_url, entry.type),
              ContentSetting::CONTENT_SETTING_ALLOW);
    scoped_mock_time_task_runner->task_runner()->FastForwardBy(
        base::Seconds(20));
    EXPECT_EQ(host_content_settings_map()->GetContentSetting(
                  target_url, target_url, entry.type),
              ContentSetting::CONTENT_SETTING_ALLOW);
    scoped_mock_time_task_runner->task_runner()->FastForwardBy(
        base::Seconds(20));
    EXPECT_EQ(host_content_settings_map()->GetContentSetting(
                  target_url, target_url, entry.type),
              ContentSetting::CONTENT_SETTING_ASK);
    EXPECT_FALSE(permission_lifetime_timer().IsRunning());
    EXPECT_TRUE(GetExpirationsPrefValue().empty());
  }
}

IN_PROC_BROWSER_TEST_F(PermissionLifetimeManagerBrowserTest,
                       PRE_PermissionExpiredAfterRestart) {
  const GURL& url = https_server()->GetURL("/empty.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  prompt_factory_->set_response_type(
      PermissionRequestManager::AutoResponseType::ACCEPT_ALL);
  int show_count = 0;
  for (const auto& entry : kTestCases) {
    SCOPED_TRACE(GetContentSettingTypeString(entry.type));
    ++show_count;
    EXPECT_CALL(*prompt_factory_, OnPermissionPromptCreated(_))
        .WillOnce([&](MockPermissionLifetimePrompt* prompt) {
          prompt->delegate()->Requests()[0]->SetLifetime(base::Seconds(30));
        });

    GURL target_url = RequestPermission(entry, url);
    prompt_factory_->WaitForPermissionBubble();

    EXPECT_EQ(show_count, prompt_factory_->show_count());

    EXPECT_EQ(host_content_settings_map()->GetContentSetting(
                  target_url, target_url, entry.type),
              ContentSetting::CONTENT_SETTING_ALLOW);
    pre_test_data_.SetByDottedPath(
        base::JoinString({GetContentSettingTypeString(entry.type), "url"}, "."),
        target_url.spec());
  }
  WritePreTestData();
}

IN_PROC_BROWSER_TEST_F(PermissionLifetimeManagerBrowserTest,
                       PermissionExpiredAfterRestart) {
  ReadPreTestData();

  for (const auto& entry : kTestCases) {
    const auto type = entry.type;
    const GURL url(*pre_test_data_.FindStringByDottedPath(
        base::JoinString({GetContentSettingTypeString(type), "url"}, ".")));
    SCOPED_TRACE(url);

    EXPECT_EQ(host_content_settings_map()->GetContentSetting(url, url, type),
              ContentSetting::CONTENT_SETTING_ALLOW);
    EXPECT_TRUE(permission_lifetime_timer().IsRunning());
    EXPECT_FALSE(GetExpirationsPrefValue().empty());
  }

  base::ScopedMockTimeMessageLoopTaskRunner scoped_mock_time_task_runner;
  permission_lifetime_manager()->RestartExpirationTimerForTesting();
  EXPECT_TRUE(permission_lifetime_timer().IsRunning());
  EXPECT_FALSE(GetExpirationsPrefValue().empty());

  scoped_mock_time_task_runner.task_runner()->FastForwardBy(base::Seconds(10));
  EXPECT_TRUE(permission_lifetime_timer().IsRunning());
  for (const auto& entry : kTestCases) {
    const auto type = entry.type;
    const GURL url(*pre_test_data_.FindStringByDottedPath(
        base::JoinString({GetContentSettingTypeString(type), "url"}, ".")));
    SCOPED_TRACE(url);
    EXPECT_EQ(host_content_settings_map()->GetContentSetting(url, url, type),
              ContentSetting::CONTENT_SETTING_ALLOW);
  }

  scoped_mock_time_task_runner.task_runner()->FastForwardBy(
      base::Seconds(30 * 4));
  EXPECT_FALSE(permission_lifetime_timer().IsRunning());
  EXPECT_TRUE(GetExpirationsPrefValue().empty());
  for (const auto& entry : kTestCases) {
    const auto type = entry.type;
    const GURL url(*pre_test_data_.FindStringByDottedPath(
        base::JoinString({GetContentSettingTypeString(type), "url"}, ".")));
    SCOPED_TRACE(url);
    EXPECT_EQ(host_content_settings_map()->GetContentSetting(url, url, type),
              ContentSetting::CONTENT_SETTING_ASK);
  }
}

IN_PROC_BROWSER_TEST_F(PermissionLifetimeManagerBrowserTest,
                       ExpirationRemovedAfterManualReset) {
  const GURL& url = https_server()->GetURL("/empty.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  prompt_factory_->set_response_type(
      PermissionRequestManager::AutoResponseType::ACCEPT_ALL);
  int show_count = 0;
  for (const auto& entry : kTestCases) {
    SCOPED_TRACE(GetContentSettingTypeString(entry.type));
    ++show_count;

    EXPECT_CALL(*prompt_factory_, OnPermissionPromptCreated(_))
        .WillOnce([&](MockPermissionLifetimePrompt* prompt) {
          prompt->delegate()->Requests()[0]->SetLifetime(base::Seconds(30));
        });
    GURL target_url = RequestPermission(entry, url);
    prompt_factory_->WaitForPermissionBubble();

    EXPECT_EQ(show_count, prompt_factory_->show_count());

    EXPECT_EQ(host_content_settings_map()->GetContentSetting(
                  target_url, target_url, entry.type),
              ContentSetting::CONTENT_SETTING_ALLOW);
    EXPECT_TRUE(permission_lifetime_timer().IsRunning());
    EXPECT_FALSE(GetExpirationsPrefValue().empty());

    host_content_settings_map()->SetContentSettingDefaultScope(
        target_url, target_url, entry.type,
        ContentSetting::CONTENT_SETTING_DEFAULT);
    EXPECT_FALSE(permission_lifetime_timer().IsRunning());
    EXPECT_TRUE(GetExpirationsPrefValue().empty());
  }
}

IN_PROC_BROWSER_TEST_F(PermissionLifetimeManagerBrowserTest,
                       DomainPermissionReset) {
  int show_count = 0;
  for (const auto& entry : kTestCases) {
    SCOPED_TRACE(GetContentSettingTypeString(entry.type));
    ++show_count;
    const GURL& url = https_server()->GetURL("host.com", "/empty.html");
    ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
    prompt_factory_->set_response_type(
        PermissionRequestManager::AutoResponseType::ACCEPT_ALL);
    EXPECT_CALL(*prompt_factory_, OnPermissionPromptCreated(_))
        .WillOnce([](MockPermissionLifetimePrompt* prompt) {
          prompt->delegate()->Requests()[0]->SetLifetime(base::TimeDelta());
        });
    GURL target_url = RequestPermission(entry, url);
    prompt_factory_->WaitForPermissionBubble();

    EXPECT_EQ(show_count, prompt_factory_->show_count());
    EXPECT_FALSE(permission_lifetime_timer().IsRunning());
    EXPECT_FALSE(GetExpirationsPrefValue().empty());

    EXPECT_EQ(host_content_settings_map()->GetContentSetting(
                  target_url, target_url, entry.type),
              ContentSetting::CONTENT_SETTING_ALLOW);

    // Navigate to another domain. It should not reset the permission.
    const GURL& other_url =
        https_server()->GetURL("other_host.com", "/empty.html");
    ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), other_url));
    EXPECT_EQ(host_content_settings_map()->GetContentSetting(
                  target_url, target_url, entry.type),
              ContentSetting::CONTENT_SETTING_ALLOW);

    // Permission Should be reset after the timeout
    WaitForCleanupAfterKeepAlive();

    EXPECT_EQ(host_content_settings_map()->GetContentSetting(
                  target_url, target_url, entry.type),
              ContentSetting::CONTENT_SETTING_ASK);
    EXPECT_TRUE(GetExpirationsPrefValue().empty());
  }
}

// Brave doesn't support Chromium's temporary grants, so "Allow this time" in
// an embedded permission prompt grants the permission until the page is
// closed.
IN_PROC_BROWSER_TEST_F(PermissionLifetimeManagerBrowserTest,
                       EmbeddedAllowThisTimeGrantsUntilPageClose) {
  const GURL& url = https_server()->GetURL("host.com", "/empty.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  prompt_factory_->set_response_type(
      PermissionRequestManager::AutoResponseType::ACCEPT_ONCE);
  EXPECT_CALL(*prompt_factory_, OnPermissionPromptCreated(_));
  const auto results = RequestEmbeddedGeolocation();
  ASSERT_EQ(1u, results.size());
  EXPECT_EQ(blink::mojom::PermissionStatus::GRANTED, results[0].status);
  EXPECT_FALSE(GetPermissionRequestManager()->IsRequestInProgress());
  EXPECT_FALSE(permission_lifetime_timer().IsRunning());
  EXPECT_FALSE(GetExpirationsPrefValue().empty());
  EXPECT_EQ(host_content_settings_map()->GetContentSetting(
                url, url, ContentSettingsType::GEOLOCATION),
            ContentSetting::CONTENT_SETTING_ALLOW);

  // Open the site in a second tab and leave it in the first one. The
  // permission is kept while a page of the site is open.
  ui_test_utils::NavigateToURLWithDisposition(
      browser(), url, ui::mojom::WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP);
  browser()->tab_strip_model()->ActivateTabAt(0);
  const GURL& other_url =
      https_server()->GetURL("other_host.com", "/empty.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), other_url));
  WaitForCleanupAfterKeepAlive();
  EXPECT_EQ(host_content_settings_map()->GetContentSetting(
                url, url, ContentSettingsType::GEOLOCATION),
            ContentSetting::CONTENT_SETTING_ALLOW);

  // Closing the last page of the site resets the permission.
  browser()->tab_strip_model()->CloseWebContentsAt(
      1, TabCloseTypes::CLOSE_USER_GESTURE);
  WaitForCleanupAfterKeepAlive();
  EXPECT_EQ(host_content_settings_map()->GetContentSetting(
                url, url, ContentSettingsType::GEOLOCATION),
            ContentSetting::CONTENT_SETTING_ASK);
  EXPECT_TRUE(GetExpirationsPrefValue().empty());
}

class PermissionLifetimeDisabledBrowserTest
    : public PermissionLifetimeManagerBrowserTest {
 public:
  PermissionLifetimeDisabledBrowserTest() {
    feature_list_.InitAndDisableFeature(features::kPermissionLifetime);
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

// Without permission lifetimes every grant is permanent, so "Allow this time"
// grants the permission like "Allow".
IN_PROC_BROWSER_TEST_F(PermissionLifetimeDisabledBrowserTest,
                       EmbeddedAllowThisTimeGrants) {
  ASSERT_FALSE(
      PermissionLifetimeManagerFactory::GetForProfile(browser()->GetProfile()));
  const GURL& url = https_server()->GetURL("host.com", "/empty.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  prompt_factory_->set_response_type(
      PermissionRequestManager::AutoResponseType::ACCEPT_ONCE);
  EXPECT_CALL(*prompt_factory_, OnPermissionPromptCreated(_));
  const auto results = RequestEmbeddedGeolocation();
  ASSERT_EQ(1u, results.size());
  EXPECT_EQ(blink::mojom::PermissionStatus::GRANTED, results[0].status);
  EXPECT_FALSE(GetPermissionRequestManager()->IsRequestInProgress());
  EXPECT_EQ(host_content_settings_map()->GetContentSetting(
                url, url, ContentSettingsType::GEOLOCATION),
            ContentSetting::CONTENT_SETTING_ALLOW);
}

IN_PROC_BROWSER_TEST_F(PermissionLifetimeManagerBrowserTest,
                       DomainPermissionResetAfterReopenWhileKeptAlive) {
  int show_count = 0;
  for (const auto& entry : kTestCases) {
    SCOPED_TRACE(GetContentSettingTypeString(entry.type));
    ++show_count;
    const GURL& url = https_server()->GetURL("host.com", "/empty.html");
    ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
    prompt_factory_->set_response_type(
        PermissionRequestManager::AutoResponseType::ACCEPT_ALL);
    EXPECT_CALL(*prompt_factory_, OnPermissionPromptCreated(_))
        .WillOnce([](MockPermissionLifetimePrompt* prompt) {
          prompt->delegate()->Requests()[0]->SetLifetime(base::TimeDelta());
        });
    GURL target_url = RequestPermission(entry, url);
    prompt_factory_->WaitForPermissionBubble();

    EXPECT_EQ(show_count, prompt_factory_->show_count());
    EXPECT_FALSE(permission_lifetime_timer().IsRunning());
    EXPECT_FALSE(GetExpirationsPrefValue().empty());

    EXPECT_EQ(host_content_settings_map()->GetContentSetting(
                  target_url, target_url, entry.type),
              ContentSetting::CONTENT_SETTING_ALLOW);

    // Navigate to another domain, original domain and again to another domain.
    // It should not reset the permission.
    const GURL& other_url =
        https_server()->GetURL("other_host.com", "/empty.html");
    ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), other_url));
    ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
    ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), other_url));
    EXPECT_EQ(host_content_settings_map()->GetContentSetting(
                  target_url, target_url, entry.type),
              ContentSetting::CONTENT_SETTING_ALLOW);

    // Permission Should be reset after the timeout
    WaitForCleanupAfterKeepAlive();

    EXPECT_EQ(host_content_settings_map()->GetContentSetting(
                  target_url, target_url, entry.type),
              ContentSetting::CONTENT_SETTING_ASK);
    EXPECT_TRUE(GetExpirationsPrefValue().empty());
  }
}

IN_PROC_BROWSER_TEST_F(PermissionLifetimeManagerBrowserTest,
                       FriendlyDomainPermissionKept) {
  int show_count = 0;
  for (const auto& entry : kTestCases) {
    SCOPED_TRACE(GetContentSettingTypeString(entry.type));
    ++show_count;
    const GURL& url = https_server()->GetURL("example.com", "/empty.html");
    ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
    prompt_factory_->set_response_type(
        PermissionRequestManager::AutoResponseType::ACCEPT_ALL);

    EXPECT_CALL(*prompt_factory_, OnPermissionPromptCreated(_))
        .WillOnce([](MockPermissionLifetimePrompt* prompt) {
          prompt->delegate()->Requests()[0]->SetLifetime(base::TimeDelta());
        });
    GURL target_url = RequestPermission(entry, url);
    prompt_factory_->WaitForPermissionBubble();

    EXPECT_EQ(show_count, prompt_factory_->show_count());
    EXPECT_FALSE(permission_lifetime_timer().IsRunning());
    EXPECT_FALSE(GetExpirationsPrefValue().empty());

    EXPECT_EQ(host_content_settings_map()->GetContentSetting(
                  target_url, target_url, entry.type),
              ContentSetting::CONTENT_SETTING_ALLOW);

    // Navigate to a subdomain, permission should be kept.
    const GURL& sub_url =
        https_server()->GetURL("sub.example.com", "/empty.html");
    ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), sub_url));
    EXPECT_EQ(host_content_settings_map()->GetContentSetting(
                  target_url, target_url, entry.type),
              ContentSetting::CONTENT_SETTING_ALLOW);
    EXPECT_FALSE(GetExpirationsPrefValue().empty());

    // Navigate to another domain. It should keep the permission.
    const GURL& other_url =
        https_server()->GetURL("other_host.com", "/empty.html");
    ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), other_url));
    EXPECT_EQ(host_content_settings_map()->GetContentSetting(
                  target_url, target_url, entry.type),
              ContentSetting::CONTENT_SETTING_ALLOW);
    EXPECT_FALSE(GetExpirationsPrefValue().empty());

    // Permission Should be reset after the timeout
    WaitForCleanupAfterKeepAlive();

    EXPECT_EQ(host_content_settings_map()->GetContentSetting(
                  target_url, target_url, entry.type),
              ContentSetting::CONTENT_SETTING_ASK);
    EXPECT_TRUE(GetExpirationsPrefValue().empty());
  }
}

IN_PROC_BROWSER_TEST_F(PermissionLifetimeManagerBrowserTest,
                       PublicSuffixListDomainPermissionReset) {
  int show_count = 0;
  for (const auto& entry : kTestCases) {
    SCOPED_TRACE(GetContentSettingTypeString(entry.type));
    ++show_count;
    const GURL& url = https_server()->GetURL("user.github.io", "/empty.html");
    ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
    prompt_factory_->set_response_type(
        PermissionRequestManager::AutoResponseType::ACCEPT_ALL);

    EXPECT_CALL(*prompt_factory_, OnPermissionPromptCreated(_))
        .WillOnce([](MockPermissionLifetimePrompt* prompt) {
          prompt->delegate()->Requests()[0]->SetLifetime(base::TimeDelta());
        });
    GURL target_url = RequestPermission(entry, url);
    prompt_factory_->WaitForPermissionBubble();

    EXPECT_EQ(show_count, prompt_factory_->show_count());
    EXPECT_FALSE(permission_lifetime_timer().IsRunning());
    EXPECT_FALSE(GetExpirationsPrefValue().empty());

    EXPECT_EQ(host_content_settings_map()->GetContentSetting(
                  target_url, target_url, entry.type),
              ContentSetting::CONTENT_SETTING_ALLOW);

    // Navigate to a subdomain, permission should be kept.
    const GURL& sub_url =
        https_server()->GetURL("sub.user.github.io", "/empty.html");
    ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), sub_url));
    EXPECT_EQ(host_content_settings_map()->GetContentSetting(
                  target_url, target_url, entry.type),
              ContentSetting::CONTENT_SETTING_ALLOW);
    EXPECT_FALSE(GetExpirationsPrefValue().empty());

    // Navigate to another domain in PSL. It should keep the permission.
    const GURL& other_url =
        https_server()->GetURL("user2.github.io", "/empty.html");
    ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), other_url));
    EXPECT_EQ(host_content_settings_map()->GetContentSetting(
                  target_url, target_url, entry.type),
              ContentSetting::CONTENT_SETTING_ALLOW);
    EXPECT_FALSE(GetExpirationsPrefValue().empty());

    // Permission Should be reset after the timeout
    WaitForCleanupAfterKeepAlive();

    EXPECT_EQ(host_content_settings_map()->GetContentSetting(
                  target_url, target_url, entry.type),
              ContentSetting::CONTENT_SETTING_ASK);
    EXPECT_TRUE(GetExpirationsPrefValue().empty());
  }
}

IN_PROC_BROWSER_TEST_F(PermissionLifetimeManagerBrowserTest,
                       PRE_DomainPermissionResetAfterRestart) {
  int show_count = 0;
  for (const auto& entry : kTestCases) {
    SCOPED_TRACE(GetContentSettingTypeString(entry.type));
    ++show_count;
    const GURL& url = https_server()->GetURL("example.com", "/empty.html");
    ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
    prompt_factory_->set_response_type(
        PermissionRequestManager::AutoResponseType::ACCEPT_ALL);

    EXPECT_CALL(*prompt_factory_, OnPermissionPromptCreated(_))
        .WillOnce([](MockPermissionLifetimePrompt* prompt) {
          prompt->delegate()->Requests()[0]->SetLifetime(base::TimeDelta());
        });
    GURL target_url = RequestPermission(entry, url);
    prompt_factory_->WaitForPermissionBubble();

    EXPECT_EQ(show_count, prompt_factory_->show_count());
    EXPECT_FALSE(permission_lifetime_timer().IsRunning());
    EXPECT_FALSE(GetExpirationsPrefValue().empty());

    EXPECT_EQ(host_content_settings_map()->GetContentSetting(
                  target_url, target_url, entry.type),
              ContentSetting::CONTENT_SETTING_ALLOW);

    pre_test_data_.SetByDottedPath(
        base::JoinString({GetContentSettingTypeString(entry.type), "url"}, "."),
        target_url.spec());
  }
  WritePreTestData();
}

IN_PROC_BROWSER_TEST_F(PermissionLifetimeManagerBrowserTest,
                       DomainPermissionResetAfterRestart) {
  ReadPreTestData();
  for (const auto& entry : kTestCases) {
    const auto type = entry.type;
    const GURL url(*pre_test_data_.FindStringByDottedPath(
        base::JoinString({GetContentSettingTypeString(type), "url"}, ".")));
    SCOPED_TRACE(url);

    EXPECT_EQ(host_content_settings_map()->GetContentSetting(url, url, type),
              ContentSetting::CONTENT_SETTING_ASK);
    EXPECT_TRUE(GetExpirationsPrefValue().empty());
  }
}

}  // namespace permissions
