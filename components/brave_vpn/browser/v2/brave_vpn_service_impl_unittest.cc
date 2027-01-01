/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/browser/v2/brave_vpn_service_impl.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "base/base64.h"
#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/strings/strcat.h"
#include "base/task/thread_pool/thread_pool_instance.h"
#include "base/test/bind.h"
#include "base/test/metrics/histogram_tester.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "base/test/values_test_util.h"
#include "base/time/time.h"
#include "base/values.h"
#include "brave/components/brave_vpn/browser/v2/metrics_reporter.h"
#include "brave/components/brave_vpn/browser/v2/test/fake_uptime_monitor.h"
#include "brave/components/brave_vpn/common/brave_vpn_utils.h"
#include "brave/components/brave_vpn/common/buildflags/buildflags.h"
#include "brave/components/brave_vpn/common/features.h"
#include "brave/components/brave_vpn/common/mojom/brave_vpn.mojom.h"
#include "brave/components/brave_vpn/common/pref_names.h"
#include "brave/components/skus/browser/skus_utils.h"
#include "brave/components/skus/browser/test/fake_skus_service.h"
#include "brave/components/skus/common/features.h"
#include "brave/components/skus/common/skus_sdk.mojom.h"
#include "brave/components/version_info/version_info.h"
#include "build/build_config.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/testing_pref_service.h"
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "components/version_info/version_info.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "net/http/http_status_code.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/weak_wrapper_shared_url_loader_factory.h"
#include "services/network/test/test_url_loader_factory.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

#if BUILDFLAG(ENABLE_BRAVE_VPN_V2_APPS)
#include "brave/components/brave_vpn/browser/v2/agent/test/fake_agent.h"
#include "brave/components/brave_vpn/browser/v2/agent/test/fake_agent_launcher.h"
#include "brave/components/brave_vpn/common/mojom/browser_agent.mojom.h"
#endif  // BUILDFLAG(ENABLE_BRAVE_VPN_V2_APPS)

namespace brave_vpn::v2 {
namespace {
constexpr char kTestDomain[] = "vpn.brave.com";
constexpr char kTestEnvironment[] = "unittest-env";
#if !BUILDFLAG(IS_ANDROID)
constexpr char kTestEmail[] = "test@example.com";

// A region as the UI passes it to SetSelectedRegion(). Only the name reaches
// the agent, so it is the only field set.
mojom::RegionPtr MakeUiRegion(std::string name) {
  auto region = mojom::Region::New();
  region->name = std::move(name);
  return region;
}
#else  // !BUILDFLAG(IS_ANDROID)
constexpr char kTestPurchaseToken[] = "test-purchase-token";
constexpr char kTestPackage[] = "com.brave.browser_nightly";
constexpr char kTestProductId[] = "test-product-id";
constexpr char kExpectedDefaultPackage[] = "com.brave.browser";
constexpr char kExpectedDefaultProductId[] = "brave-firewall-vpn-premium";

// A region list as the server sends it.
constexpr char kServerRegionsJson[] = R"([
  {"name": "eu-de", "name-pretty": "Germany"},
  {"name": "na-usa", "name-pretty": "USA"}
])";

// The payload the Java side receives: base64 of a flat JSON dict. Returns
// nullopt if either layer fails to decode, so a malformed payload fails the
// test instead of silently comparing empty values.
std::optional<base::DictValue> DecodePurchaseToken(const std::string& encoded) {
  std::string json;
  if (!base::Base64Decode(encoded, &json)) {
    return std::nullopt;
  }
  return base::test::ParseJsonDict(json, base::JSON_PARSE_RFC);
}
#endif  // !BUILDFLAG(IS_ANDROID)

#if BUILDFLAG(ENABLE_BRAVE_VPN_V2_APPS)
constexpr char kTestHostname[] = "us-east-1.example.com";

// Region selections as the agent reports them. The conversion of the region
// itself is covered by region_conversions_unittest.cc, so the regions here
// carry only a name.
mojom::VpnRegionPtr MakeAgentRegion(std::string name) {
  auto region = mojom::VpnRegion::New();
  region->name = std::move(name);
  return region;
}

// A region the user picked.
mojom::VpnRegionSelectionPtr MakePickedSelection(std::string name) {
  return mojom::VpnRegionSelection::New(/*is_automatic=*/false,
                                        MakeAgentRegion(std::move(name)));
}

// Automatic selection, resolved to |name| or unresolved if it's null.
mojom::VpnRegionSelectionPtr MakeAutomaticSelection(
    std::optional<std::string> name) {
  return mojom::VpnRegionSelection::New(
      /*is_automatic=*/true,
      name ? MakeAgentRegion(std::move(*name)) : nullptr);
}

// Records the observer events the agent-driven flows depend on: connection
// state changes, selected region changes, smart proxy routing changes, allow
// LAN traffic changes, and agent failures.
class ConnectionStateRecorder : public mojom::ServiceObserver {
 public:
  void Observe(mojom::ServiceHandler* service) {
    service->AddObserver(receiver_.BindNewPipeAndPassRemote());
  }

  const std::vector<mojom::ConnectionState>& states() const { return states_; }
  const std::vector<std::string>& selected_regions() const {
    return selected_regions_;
  }
  const std::vector<bool>& auto_reconnect_states() const {
    return auto_reconnect_states_;
  }
  const std::vector<bool>& smart_proxy_routing_states() const {
    return smart_proxy_routing_states_;
  }
  const std::vector<bool>& allow_lan_traffic_states() const {
    return allow_lan_traffic_states_;
  }

  size_t agent_failures() const { return agent_failures_; }

  // Returns once everything the service has sent so far has arrived here, so
  // a test can assert on what was not sent as well as on what was.
  void FlushForTesting() { receiver_.FlushForTesting(); }

  // mojom::ServiceObserver:
  void OnConnectionStateChanged(mojom::ConnectionState state) override {
    states_.push_back(state);
  }
  void OnPurchasedStateChanged(
      mojom::PurchasedState state,
      const std::optional<std::string>& description) override {}
  void OnSelectedRegionChanged(mojom::RegionPtr region) override {
    selected_regions_.push_back(region->is_automatic
                                    ? base::StrCat({"auto(", region->name, ")"})
                                    : region->name);
  }
  void OnAutoReconnectStateChanged(bool enabled) override {
    auto_reconnect_states_.push_back(enabled);
  }
  void OnSmartProxyRoutingStateChanged(bool enabled) override {
    smart_proxy_routing_states_.push_back(enabled);
  }
  void OnAllowLanTrafficStateChanged(bool enabled) override {
    allow_lan_traffic_states_.push_back(enabled);
  }
  void OnAgentFailure() override { ++agent_failures_; }

 private:
  std::vector<mojom::ConnectionState> states_;
  std::vector<std::string> selected_regions_;
  std::vector<bool> auto_reconnect_states_;
  std::vector<bool> smart_proxy_routing_states_;
  std::vector<bool> allow_lan_traffic_states_;
  size_t agent_failures_ = 0;
  mojo::Receiver<mojom::ServiceObserver> receiver_{this};
};
#endif  // BUILDFLAG(ENABLE_BRAVE_VPN_V2_APPS)
}  // namespace

class BraveVpnServiceImplTest : public testing::Test {
 public:
  BraveVpnServiceImplTest() {
    scoped_feature_list_.InitWithFeatures(
        {skus::features::kSkusFeature, features::kBraveVPN}, {});
  }

  void SetUp() override {
    brave_vpn::RegisterLocalStatePrefs(local_pref_service_.registry());
    brave_vpn::RegisterProfilePrefs(profile_pref_service_.registry());
  }

  void TearDown() override {
    base::ThreadPoolInstance::Get()->FlushForTesting();
  }

  mojo::PendingRemote<skus::mojom::SkusService> GetSkusService() {
    ++skus_bind_count_;
    return fake_skus_service_.MakeRemote();
  }

  void CreateService() {
    service_ = std::make_unique<BraveVpnServiceImpl>(
        &local_pref_service_, &profile_pref_service_,
        uptime_monitor_.GetWeakPtr(), url_loader_factory_.GetSafeWeakWrapper(),
        base::BindRepeating(&BraveVpnServiceImplTest::GetSkusService,
                            base::Unretained(this)));
#if BUILDFLAG(ENABLE_BRAVE_VPN_V2_APPS)
    // Replace the inert agent client the constructor made with one that never
    // talks to the real agent, so tests are properly isolated.
    ASSERT_TRUE(service_->agent_client_);
    ASSERT_EQ(service_->agent_client_->state(),
              AgentClient::State::kDisconnected);
    ReplaceAgentClientWithFake();
    // Replace the real agent launcher with one that does not launch anything
    // but captures a callback and counts launch attempts.
    ReplaceAgentLauncherWithFake();
#endif  // BUILDFLAG(ENABLE_BRAVE_VPN_V2_APPS)
  }

  void ShutdownService() { service_->Shutdown(); }

  void BlockVPNByPolicy(bool value) {
    profile_pref_service_.SetManagedPref(prefs::kManagedBraveVPNDisabled,
                                         base::Value(value));
    EXPECT_EQ(brave_vpn::IsBraveVPNDisabledByPolicy(&profile_pref_service_),
              value);
  }

  std::vector<std::string> GetAllRegionNames() {
    base::test::TestFuture<std::vector<mojom::RegionPtr>> future;
    service_->GetAllRegions(future.GetCallback());
    std::vector<std::string> names;
    for (const auto& region : future.Take()) {
      names.push_back(region->name);
    }
    return names;
  }

#if BUILDFLAG(IS_ANDROID)
  std::string GetPurchaseToken() {
    base::test::TestFuture<std::string> future;
    service_->GetPurchaseToken(future.GetCallback<const std::string&>());
    return future.Take();
  }

  // Answers every request with |body| and |status|. If |request_url| is set, it
  // receives the URL of the last request.
  void RespondToRequestsWith(std::string body,
                             net::HttpStatusCode status,
                             GURL* request_url = nullptr) {
    url_loader_factory_.SetInterceptor(base::BindLambdaForTesting(
        [this, body = std::move(body), status,
         request_url](const network::ResourceRequest& request) {
          if (request_url) {
            *request_url = request.url;
          }
          url_loader_factory_.AddResponse(request.url.spec(), body, status);
        }));
  }
#else  // BUILDFLAG(IS_ANDROID)
  void SetPurchasedState(mojom::PurchasedState state) {
    service_->SetPurchasedStateForTesting(service_->GetCurrentEnvironment(),
                                          state);
  }

  // (available, enabled)
  std::tuple<bool, bool> GetAutoReconnectState() {
    base::test::TestFuture<bool, bool> future;
    service_->GetAutoReconnectState(future.GetCallback());
    return future.Take();
  }

  bool GetSmartProxyRoutingState() {
    base::test::TestFuture<bool> future;
    service_->GetSmartProxyRoutingState(future.GetCallback());
    return future.Take();
  }

  // (available, enabled)
  std::tuple<bool, bool> GetAllowLanTraffic() {
    base::test::TestFuture<bool, bool> future;
    service_->GetAllowLanTraffic(future.GetCallback());
    return future.Take();
  }

  // (app version, OS, hostname, time zone)
  std::tuple<std::string, std::string, std::string, std::string>
  GetSupportData() {
    base::test::TestFuture<std::string, std::string, std::string, std::string>
        future;
    service_->GetSupportData(
        future.GetCallback<const std::string&, const std::string&,
                           const std::string&, const std::string&>());
    return future.Take();
  }

  mojom::RegionPtr GetSelectedRegion() {
    base::test::TestFuture<mojom::RegionPtr> future;
    service_->GetSelectedRegion(future.GetCallback());
    return future.Take();
  }

  // Calls every entry point that sends something to the agent.
  void CallEveryAgentAction() {
    service_->Connect();
    service_->Disconnect();
    service_->ToggleConnection();
    service_->ResetConnectionState();
    service_->SetSelectedRegion(MakeUiRegion("de"));
    service_->ClearSelectedRegion();
    service_->EnableAutoReconnect(true);
    service_->EnableSmartProxyRouting(true);
    service_->AllowLanTraffic(true);
  }

  void ExpectAgentSettingsUnavailable() {
    EXPECT_THAT(GetAllRegionNames(), testing::IsEmpty());
    EXPECT_TRUE(GetSelectedRegion().Equals(mojom::Region::New()));
    EXPECT_EQ(GetAutoReconnectState(), std::make_tuple(false, false));
    EXPECT_FALSE(GetSmartProxyRoutingState());
    EXPECT_EQ(GetAllowLanTraffic(), std::make_tuple(false, false));
    EXPECT_TRUE(std::get<2>(GetSupportData()).empty());
  }
#endif  // BUILDFLAG(IS_ANDROID)

#if BUILDFLAG(ENABLE_BRAVE_VPN_V2_APPS)
  // Mirrors the wiring in BraveVpnServiceImpl's constructor. Keep in sync.
  void ReplaceAgentClientWithFake() {
    service_->agent_client_->RemoveObserver(service_.get());
    service_->agent_client_ = AgentClient::CreateForTesting(
        /*browser_endpoint=*/service_.get(),
        fake_agent_.GetServerNameProvider(), fake_agent_.GetConnector(),
        /*tick_clock=*/nullptr);
    service_->agent_client_->AddObserver(service_.get());
  }

  void ReplaceAgentLauncherWithFake() {
    service_->agent_launcher_ =
        std::make_unique<FakeAgentLauncher>(&launch_record_);
  }

  void UpdateAgentConnection(mojom::PurchasedState state) {
    service_->UpdateAgentConnection(state);
  }
  void NotifyAgentConnected() { service_->OnAgentConnected(); }
  void NotifyAgentSessionStable() { service_->OnAgentSessionStable(); }
  void NotifyAgentNotRunning() { service_->OnAgentNotRunning(); }
  void NotifyAgentDisconnected() { service_->OnAgentDisconnected(); }
  void NotifyAgentConnectionFailed(AgentClient::Error error) {
    service_->OnAgentConnectionFailed(error);
  }
  void NotifyAgentLaunchFailed(AgentLauncher::LaunchError error) {
    service_->OnAgentLaunchFailed(error);
  }

  // Calls the service the way the agent does through BrowserEndpoint. As with
  // the real thing, only valid between NotifyAgentConnected() and
  // NotifyAgentDisconnected().
  void ReportAgentConnectionState(
      mojom::VpnConnectionState state,
      std::optional<std::string> error_message = std::nullopt) {
    service_->OnConnectionStateChanged(state, error_message);
  }
  void ReportAgentRegionSelection(mojom::VpnRegionSelectionPtr selection) {
    service_->OnRegionSelectionChanged(std::move(selection));
  }
  void ReportAgentAutoReconnectState(bool enabled) {
    service_->OnAutoReconnectStateChanged(enabled);
  }
  void ReportAgentSmartProxyRoutingState(bool enabled) {
    service_->OnSmartProxyRoutingStateChanged(enabled);
  }
  void ReportAgentAllowLanTrafficState(bool enabled) {
    service_->OnAllowLanTrafficStateChanged(enabled);
  }
  void ReportAgentLastHostname(const std::string& hostname) {
    service_->OnLastHostnameChanged(hostname);
  }

  // Opens a real session with the fake agent, the way a purchase does.
  void StartAgentSession() {
    UpdateAgentConnection(mojom::PurchasedState::PURCHASED);
    ASSERT_TRUE(base::test::RunUntil([&] {
      return has_agent_state() && agent_client()->browser_host();
    })) << "the fake agent never accepted the connection";
  }

  bool has_agent_state() const { return service_->agent_state_.has_value(); }

  AgentClient* agent_client() { return service_->agent_client_.get(); }

  void SetConnectionState(mojom::ConnectionState state) {
    service_->SetConnectionStateForTesting(state);
  }
  mojom::ConnectionState connection_state() const {
    return service_->GetConnectionState();
  }

#endif  // BUILDFLAG(ENABLE_BRAVE_VPN_V2_APPS)

 protected:
  base::test::TaskEnvironment task_environment_;
  base::test::ScopedFeatureList scoped_feature_list_;
  TestingPrefServiceSimple local_pref_service_;
  sync_preferences::TestingPrefServiceSyncable profile_pref_service_;
  network::TestURLLoaderFactory url_loader_factory_;
  skus::FakeSkusService fake_skus_service_;
  int skus_bind_count_ = 0;
  FakeUptimeMonitor uptime_monitor_;
#if BUILDFLAG(ENABLE_BRAVE_VPN_V2_APPS)
  FakeAgent fake_agent_;
  FakeAgentLauncher::Record launch_record_;
#endif  // BUILDFLAG(ENABLE_BRAVE_VPN_V2_APPS)
  // Declared last so it is destroyed before the prefs, the fake SKUS
  // service, and the fake agent it points at.
  std::unique_ptr<BraveVpnServiceImpl> service_;
};

TEST_F(BraveVpnServiceImplTest, ConstructorCreatesWorkingManager) {
  CreateService();

  // The stub manager's contract: unresolved reads as not-purchased.
  EXPECT_FALSE(service_->IsPurchased());
  EXPECT_EQ(service_->GetCurrentEnvironment(), skus::GetDefaultEnvironment());
  EXPECT_EQ(skus_bind_count_, 0);
}

TEST_F(BraveVpnServiceImplTest, EnvironmentComesFromLocalPrefs) {
  CreateService();
  local_pref_service_.SetString(prefs::kBraveVPNEnvironment, kTestEnvironment);
  EXPECT_EQ(service_->GetCurrentEnvironment(), kTestEnvironment);
}

TEST_F(BraveVpnServiceImplTest, LoadPurchasedStateConnectsToSkus) {
  CreateService();
  service_->LoadPurchasedState(kTestDomain);
  EXPECT_EQ(skus_bind_count_, 1);
}

// Every entry point that delegates to the manager must return a safe default
// (not crash) after KeyedService::Shutdown destroys it. This is the test that
// guards the null-checks in the service; a newly added delegating method that
// forgets its guard should extend this test.
TEST_F(BraveVpnServiceImplTest, SafeDefaultsAfterShutdown) {
  CreateService();
  ShutdownService();

  EXPECT_FALSE(service_->IsPurchased());
  EXPECT_TRUE(service_->GetCurrentEnvironment().empty());

  // Must not crash.
  service_->ReloadPurchasedState();
  service_->LoadPurchasedState(kTestDomain);
  EXPECT_EQ(skus_bind_count_, 0);
  {
    base::test::TestFuture<mojom::PurchasedInfoPtr> future;
    service_->GetPurchasedState(future.GetCallback());
    const mojom::PurchasedInfoPtr& info = future.Get();
    ASSERT_TRUE(info);
    EXPECT_EQ(info->state, mojom::PurchasedState::NOT_PURCHASED);
    EXPECT_EQ(info->description, std::nullopt);
  }

#if BUILDFLAG(ENABLE_BRAVE_VPN_V2_APPS)
  // The agent client is gone; the mapping must not dereference it.
  UpdateAgentConnection(mojom::PurchasedState::PURCHASED);
  UpdateAgentConnection(mojom::PurchasedState::NOT_PURCHASED);

  service_->ReconnectToAgent();

  // In the order the client produces them: the service counts on a session
  // having been announced by the time it is called stable.
  NotifyAgentNotRunning();
  NotifyAgentConnectionFailed(AgentClient::Error::kServerNotResponding);
  NotifyAgentLaunchFailed(AgentLauncher::LaunchError::kLaunchFailed);
  NotifyAgentConnected();
  NotifyAgentSessionStable();
  NotifyAgentDisconnected();
  EXPECT_EQ(launch_record_.launch_count(), 0u);
#endif  // BUILDFLAG(ENABLE_BRAVE_VPN_V2_APPS)

#if !BUILDFLAG(IS_ANDROID)
  {
    base::test::TestFuture<bool, std::string> future;
    service_->CreateSupportTicket(
        kTestEmail, "subject", "body",
        future.GetCallback<bool, const std::string&>());
    EXPECT_FALSE(future.Get<0>());
    EXPECT_TRUE(future.Get<1>().empty());
  }
  CallEveryAgentAction();
  ExpectAgentSettingsUnavailable();
  service_->RecordWidgetUsageMetrics(/*new_usage=*/true);
#else   // !BUILDFLAG(IS_ANDROID)
  // The API client is gone, so no request goes out.
  EXPECT_THAT(GetAllRegionNames(), testing::IsEmpty());

  // The purchase token comes straight from the prefs, which outlive the
  // service, so this one keeps working rather than degrading to a default.
  {
    profile_pref_service_.SetString(prefs::kBraveVPNPackageAndroid,
                                    kTestPackage);
    const std::optional<base::DictValue> payload =
        DecodePurchaseToken(GetPurchaseToken());
    ASSERT_TRUE(payload);
    EXPECT_THAT(*payload, base::test::DictionaryHasValue(
                              "package", base::Value(kTestPackage)));
  }
  service_->RecordAllMetrics();
  service_->RecordAndroidBackgroundP3A(-1, -1);
#endif  // !BUILDFLAG(IS_ANDROID)
}

#if BUILDFLAG(IS_ANDROID)

// The Java side hands this payload to account.brave.com verbatim, so both the
// encoding and the exact key names are contract.
TEST_F(BraveVpnServiceImplTest, PurchaseTokenFallsBackToReleaseDefaults) {
  CreateService();

  const std::optional<base::DictValue> payload =
      DecodePurchaseToken(GetPurchaseToken());
  ASSERT_TRUE(payload);

  base::DictValue expected;
  expected.Set("type", "android");
  expected.Set("raw_receipt", "");
  expected.Set("package", kExpectedDefaultPackage);
  expected.Set("subscription_id", kExpectedDefaultProductId);
  EXPECT_EQ(*payload, expected);
}

TEST_F(BraveVpnServiceImplTest, PurchaseTokenReflectsPrefs) {
  CreateService();

  profile_pref_service_.SetString(prefs::kBraveVPNPackageAndroid, kTestPackage);
  {
    const std::optional<base::DictValue> payload =
        DecodePurchaseToken(GetPurchaseToken());
    ASSERT_TRUE(payload);

    EXPECT_THAT(*payload, base::test::DictionaryHasValue(
                              "package", base::Value(kTestPackage)));
    EXPECT_THAT(*payload,
                base::test::DictionaryHasValue("raw_receipt", base::Value("")));
    EXPECT_THAT(*payload,
                base::test::DictionaryHasValue(
                    "subscription_id", base::Value(kExpectedDefaultProductId)));
  }
  profile_pref_service_.SetString(prefs::kBraveVPNPurchaseTokenAndroid,
                                  kTestPurchaseToken);
  profile_pref_service_.SetString(prefs::kBraveVPNProductIdAndroid,
                                  kTestProductId);
  {
    const std::optional<base::DictValue> payload =
        DecodePurchaseToken(GetPurchaseToken());
    ASSERT_TRUE(payload);

    EXPECT_THAT(*payload, base::test::DictionaryHasValue(
                              "raw_receipt", base::Value(kTestPurchaseToken)));
    EXPECT_THAT(*payload, base::test::DictionaryHasValue(
                              "package", base::Value(kTestPackage)));
    EXPECT_THAT(*payload, base::test::DictionaryHasValue(
                              "subscription_id", base::Value(kTestProductId)));
  }
}

TEST_F(BraveVpnServiceImplTest, AllRegionsComeFromServer) {
  CreateService();

  GURL request_url;
  RespondToRequestsWith(kServerRegionsJson, net::HTTP_OK, &request_url);

  EXPECT_THAT(GetAllRegionNames(), testing::ElementsAre("eu-de", "na-usa"));
  EXPECT_THAT(request_url.path(),
              testing::EndsWith(
                  base::StrCat({"/", mojom::kRegionPrecisionCityByCountry})));
}

TEST_F(BraveVpnServiceImplTest, AllRegionsAreEmptyWhenFetchFails) {
  CreateService();

  RespondToRequestsWith(kServerRegionsJson, net::HTTP_INTERNAL_SERVER_ERROR);
  EXPECT_THAT(GetAllRegionNames(), testing::IsEmpty());

  RespondToRequestsWith("not json", net::HTTP_OK);
  EXPECT_THAT(GetAllRegionNames(), testing::IsEmpty());
}

TEST_F(BraveVpnServiceImplTest, ForegroundSessionIsReportedAsUsage) {
  CreateService();
  service_->RecordAllMetrics();
  EXPECT_FALSE(
      local_pref_service_.GetTime(prefs::kBraveVPNLastUseTime).is_null());
}

TEST_F(BraveVpnServiceImplTest, BackgroundSessionIsReportedAsUsage) {
  CreateService();
  const int64_t now = base::Time::Now().InMillisecondsSinceUnixEpoch();
  service_->RecordAndroidBackgroundP3A(/*session_start_time_ms=*/now - 1,
                                       /*session_end_time_ms=*/now);
  EXPECT_FALSE(
      local_pref_service_.GetTime(prefs::kBraveVPNLastUseTime).is_null());
}

#else  // BUILDFLAG(IS_ANDROID)

// With no agent session, in any desktop build, the agent's settings read as
// unavailable and off, and actions are dropped rather than crash.
TEST_F(BraveVpnServiceImplTest, AgentSettingsAreUnavailableWithoutSession) {
  CreateService();
  CallEveryAgentAction();
  ExpectAgentSettingsUnavailable();
}

TEST_F(BraveVpnServiceImplTest, SupportDataDescribesThisBrowser) {
  CreateService();
  const auto support_data = GetSupportData();
  EXPECT_EQ(std::get<0>(support_data),
            version_info::GetBraveVersionWithoutChromiumMajorVersion());
  EXPECT_EQ(std::get<1>(support_data), version_info::GetOSType());
}

TEST_F(BraveVpnServiceImplTest, WidgetUsageIsReported) {
  base::HistogramTester histogram_tester;
  CreateService();
  service_->RecordWidgetUsageMetrics(/*new_usage=*/true);
  histogram_tester.ExpectUniqueSample(kWidgetUsageHistogramName, 0, 1);
}

// The connected share of the browser usage time is reported to purchased users
// only, starting with the purchase.
TEST_F(BraveVpnServiceImplTest, PurchaseStartsConnectedDurationReports) {
  base::HistogramTester histogram_tester;
  CreateService();
  histogram_tester.ExpectTotalCount(kConnectedDurationHistogramName, 0);

  SetPurchasedState(mojom::PurchasedState::PURCHASED);
  EXPECT_TRUE(base::test::RunUntil([&] {
    return histogram_tester.GetBucketCount(kConnectedDurationHistogramName,
                                           0) == 1;
  }));
}

#endif  // BUILDFLAG(IS_ANDROID)

#if BUILDFLAG(ENABLE_BRAVE_VPN_V2_APPS)

TEST_F(BraveVpnServiceImplTest, PurchasedStateDrivesAgentConnection) {
  CreateService();
  ASSERT_TRUE(agent_client());
  ASSERT_EQ(agent_client()->state(), AgentClient::State::kDisconnected);

  UpdateAgentConnection(mojom::PurchasedState::PURCHASED);
  EXPECT_EQ(agent_client()->state(), AgentClient::State::kConnecting);

  // The recoverable states leave a live connection alone: each can coexist with
  // a running tunnel, and the person still has to be able to disconnect it.
  for (const mojom::PurchasedState state :
       {mojom::PurchasedState::LOADING, mojom::PurchasedState::SESSION_EXPIRED,
        mojom::PurchasedState::FAILED,
        mojom::PurchasedState::OUT_OF_CREDENTIALS}) {
    UpdateAgentConnection(state);
    EXPECT_EQ(agent_client()->state(), AgentClient::State::kConnecting)
        << "dropped the connection on " << static_cast<int>(state);
  }

  UpdateAgentConnection(mojom::PurchasedState::NOT_PURCHASED);
  EXPECT_EQ(agent_client()->state(), AgentClient::State::kDisconnected);
}

TEST_F(BraveVpnServiceImplTest, PolicyDisabledKeepsAgentDisconnected) {
  BlockVPNByPolicy(true);
  CreateService();
  UpdateAgentConnection(mojom::PurchasedState::PURCHASED);
  EXPECT_EQ(agent_client()->state(), AgentClient::State::kDisconnected);
}

TEST_F(BraveVpnServiceImplTest, AgentNotRunningLaunchesAgent) {
  CreateService();
  ASSERT_EQ(launch_record_.launch_count(), 0u);

  NotifyAgentNotRunning();

  ASSERT_EQ(launch_record_.launch_count(), 1u);
  EXPECT_TRUE(launch_record_.failure_callbacks.back());
}

// Only a missing agent justifies a launch. A refusal means the agent is right
// there and said no; a disconnect means it was there a moment ago. Starting a
// second instance in either case would be wrong.
TEST_F(BraveVpnServiceImplTest, OnlyMissingAgentTriggersLaunch) {
  CreateService();
  UpdateAgentConnection(mojom::PurchasedState::PURCHASED);

  NotifyAgentDisconnected();
  NotifyAgentConnectionFailed(AgentClient::Error::kClientRejected);

  EXPECT_EQ(launch_record_.launch_count(), 0u);
}

// A launch that never happened leaves nothing to connect to, so the retry loop
// stops. The next user-initiated connect starts a fresh sequence, which is the
// only way back.
TEST_F(BraveVpnServiceImplTest, AgentLaunchFailureStopsRetrying) {
  CreateService();
  UpdateAgentConnection(mojom::PurchasedState::PURCHASED);
  ASSERT_EQ(agent_client()->state(), AgentClient::State::kConnecting);

  NotifyAgentNotRunning();
  ASSERT_EQ(launch_record_.launch_count(), 1u);
  launch_record_.TakeFailureCallback(0).Run(
      AgentLauncher::LaunchError::kAppNotFound);

  EXPECT_EQ(agent_client()->state(), AgentClient::State::kDisconnected);
}

// The launcher is gone after Shutdown(), but the failure callback is bound to
// the still-live service, so it can arrive afterwards and must not dereference
// the agent client.
TEST_F(BraveVpnServiceImplTest, LaunchFailureAfterShutdownDoesNotCrash) {
  CreateService();
  UpdateAgentConnection(mojom::PurchasedState::PURCHASED);
  NotifyAgentNotRunning();
  ASSERT_EQ(launch_record_.launch_count(), 1u);
  AgentLauncher::LaunchFailureCallback failure =
      launch_record_.TakeFailureCallback(0);

  ShutdownService();

  // Must not crash.
  std::move(failure).Run(AgentLauncher::LaunchError::kLaunchFailed);
}

// A launch failure that arrives after the agent got connected anyways says
// nothing about the session that is now live, and resetting the client on it is
// what left the VPN unrecoverable until the person acted again.
TEST_F(BraveVpnServiceImplTest, StaleLaunchFailureKeepsLiveSession) {
  CreateService();

  // The client could not reach the agent, so the service starts one.
  NotifyAgentNotRunning();
  ASSERT_EQ(launch_record_.launch_count(), 1u);
  AgentLauncher::LaunchFailureCallback stale_failure =
      launch_record_.TakeFailureCallback(0);

  // The agent spawns while that launch is still in flight, and the client
  // establishes a session.
  UpdateAgentConnection(mojom::PurchasedState::PURCHASED);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return agent_client()->state() == AgentClient::State::kConnected;
  })) << "the fake agent never accepted the connection";

  // Only now does the launch report: nothing about the live session changes.
  std::move(stale_failure).Run(AgentLauncher::LaunchError::kLaunchFailed);

  EXPECT_EQ(agent_client()->state(), AgentClient::State::kConnected);
  EXPECT_TRUE(agent_client()->browser_host());
  EXPECT_EQ(fake_agent_.session_count(), 1u);
}

TEST_F(BraveVpnServiceImplTest, AgentErrorShowsConnectFailure) {
  CreateService();
  ASSERT_EQ(connection_state(), mojom::ConnectionState::DISCONNECTED);

  NotifyAgentConnectionFailed(AgentClient::Error::kServerUnreachable);
  EXPECT_EQ(connection_state(), mojom::ConnectionState::CONNECT_NO_AGENT);
  EXPECT_FALSE(service_->GetLastConnectionError().empty());
}

TEST_F(BraveVpnServiceImplTest, StableSessionClearsConnectFailure) {
  CreateService();
  ASSERT_EQ(connection_state(), mojom::ConnectionState::DISCONNECTED);

  NotifyAgentConnectionFailed(AgentClient::Error::kServerUnreachable);
  ASSERT_EQ(connection_state(), mojom::ConnectionState::CONNECT_NO_AGENT);
  // A session is stable only after it was announced. The agent reported nothing
  // on this one, so what replaces the failure is the default.
  NotifyAgentConnected();
  NotifyAgentSessionStable();
  EXPECT_EQ(connection_state(), mojom::ConnectionState::DISCONNECTED);
}

// Acceptance alone is not enough. An agent that crashes on startup reaches
// OnAgentConnected() on every cycle, so clearing there would hide a crash loop
// behind a UI that looks fine.
TEST_F(BraveVpnServiceImplTest, ConnectingAloneDoesNotClearTheError) {
  CreateService();
  ASSERT_EQ(connection_state(), mojom::ConnectionState::DISCONNECTED);

  NotifyAgentConnectionFailed(AgentClient::Error::kServerUnreachable);
  ASSERT_EQ(connection_state(), mojom::ConnectionState::CONNECT_NO_AGENT);

  NotifyAgentConnected();
  EXPECT_EQ(connection_state(), mojom::ConnectionState::CONNECT_NO_AGENT);
}

// The real connection state that arrived in the meantime must survive.
TEST_F(BraveVpnServiceImplTest, StableSessionLeavesNonErrorStateAlone) {
  CreateService();
  SetConnectionState(mojom::ConnectionState::CONNECTED);
  ASSERT_EQ(connection_state(), mojom::ConnectionState::CONNECTED);

  NotifyAgentSessionStable();
  EXPECT_EQ(connection_state(), mojom::ConnectionState::CONNECTED);
}

// Nothing the agent reported can be shown once its session is gone: nobody is
// left to say the tunnel is up, to finish a connect, or to stand behind an
// error.
TEST_F(BraveVpnServiceImplTest, AgentDisconnectionResetsAgentReportedState) {
  CreateService();

  for (const mojom::VpnConnectionState state :
       {mojom::VpnConnectionState::kConnected,
        mojom::VpnConnectionState::kConnecting,
        mojom::VpnConnectionState::kDisconnecting,
        mojom::VpnConnectionState::kWaitingRetry,
        mojom::VpnConnectionState::kConnectFailed,
        mojom::VpnConnectionState::kInternalError}) {
    NotifyAgentConnected();
    ReportAgentConnectionState(state, "reported by the agent");
    ASSERT_NE(connection_state(), mojom::ConnectionState::DISCONNECTED)
        << "reported " << state;
    ASSERT_FALSE(service_->GetLastConnectionError().empty());

    NotifyAgentDisconnected();
    EXPECT_EQ(connection_state(), mojom::ConnectionState::DISCONNECTED)
        << "reported " << state;
    EXPECT_TRUE(service_->GetLastConnectionError().empty())
        << "reported " << state;
  }
}

// What the agent reports about the tunnel is what the service shows, in the
// states the UI knows.
TEST_F(BraveVpnServiceImplTest, AgentReportedConnectionStateIsPublished) {
  CreateService();
  NotifyAgentConnected();

  // Ordered so that every report changes the state shown.
  const struct {
    mojom::VpnConnectionState reported;
    mojom::ConnectionState expected;
  } kCases[] = {
      {mojom::VpnConnectionState::kConnecting,
       mojom::ConnectionState::CONNECTING},
      {mojom::VpnConnectionState::kConnected,
       mojom::ConnectionState::CONNECTED},
      {mojom::VpnConnectionState::kDisconnecting,
       mojom::ConnectionState::DISCONNECTING},
      {mojom::VpnConnectionState::kDisconnected,
       mojom::ConnectionState::DISCONNECTED},
      {mojom::VpnConnectionState::kWaitingRetry,
       mojom::ConnectionState::CONNECTING},
      {mojom::VpnConnectionState::kConnectFailed,
       mojom::ConnectionState::CONNECT_FAILED},
      {mojom::VpnConnectionState::kInternalError,
       mojom::ConnectionState::CONNECT_NOT_ALLOWED},
  };
  for (const auto& test_case : kCases) {
    ReportAgentConnectionState(test_case.reported);
    EXPECT_EQ(connection_state(), test_case.expected)
        << "reported " << test_case.reported;
  }
}

// Only an established connection counts as a VPN usage.
TEST_F(BraveVpnServiceImplTest, AgentReportedConnectionIsReportedAsUsage) {
  CreateService();
  NotifyAgentConnected();

  ReportAgentConnectionState(mojom::VpnConnectionState::kConnecting);
  EXPECT_TRUE(
      local_pref_service_.GetTime(prefs::kBraveVPNLastUseTime).is_null());

  ReportAgentConnectionState(mojom::VpnConnectionState::kConnected);
  EXPECT_FALSE(
      local_pref_service_.GetTime(prefs::kBraveVPNLastUseTime).is_null());
}

TEST_F(BraveVpnServiceImplTest, AgentReportedErrorIsTheLastConnectionError) {
  CreateService();
  NotifyAgentConnected();

  ReportAgentConnectionState(mojom::VpnConnectionState::kConnectFailed,
                             "no route to host");
  EXPECT_EQ(connection_state(), mojom::ConnectionState::CONNECT_FAILED);
  EXPECT_EQ(service_->GetLastConnectionError(), "no route to host");

  // A report without an error replaces the old one rather than keeping it.
  ReportAgentConnectionState(mojom::VpnConnectionState::kDisconnected);
  EXPECT_EQ(connection_state(), mojom::ConnectionState::DISCONNECTED);
  EXPECT_TRUE(service_->GetLastConnectionError().empty());
}

// The agent reporting on a brand-new session is no more proof that the agent is
// healthy than the session itself. The failure stays until the session is
// stable, and what the agent said in the meantime is what replaces it.
TEST_F(BraveVpnServiceImplTest, AgentReportWaitsBehindFailureUntilStable) {
  CreateService();
  NotifyAgentConnectionFailed(AgentClient::Error::kServerUnreachable);
  ASSERT_EQ(connection_state(), mojom::ConnectionState::CONNECT_NO_AGENT);

  NotifyAgentConnected();
  ReportAgentConnectionState(mojom::VpnConnectionState::kConnected);
  EXPECT_EQ(connection_state(), mojom::ConnectionState::CONNECT_NO_AGENT);
  EXPECT_FALSE(service_->GetLastConnectionError().empty());

  NotifyAgentSessionStable();
  EXPECT_EQ(connection_state(), mojom::ConnectionState::CONNECTED);
  EXPECT_TRUE(service_->GetLastConnectionError().empty());
}

// A report held back behind a failure belongs to its session. If that session
// dies before it is stable, the failure stays, and the next session starts from
// what its own agent says rather than from what the last one did.
TEST_F(BraveVpnServiceImplTest, HeldAgentReportIsDroppedWithItsSession) {
  CreateService();
  NotifyAgentConnectionFailed(AgentClient::Error::kServerUnreachable);

  NotifyAgentConnected();
  ReportAgentConnectionState(mojom::VpnConnectionState::kConnected);
  NotifyAgentDisconnected();
  EXPECT_EQ(connection_state(), mojom::ConnectionState::CONNECT_NO_AGENT);
  EXPECT_FALSE(service_->GetLastConnectionError().empty());

  NotifyAgentConnected();
  NotifyAgentSessionStable();
  EXPECT_EQ(connection_state(), mojom::ConnectionState::DISCONNECTED);
}

// The record of what the agent reported exists exactly while a session does,
// which is what lets the handlers assume one.
TEST_F(BraveVpnServiceImplTest, AgentStateLivesExactlyAsLongAsTheSession) {
  CreateService();
  EXPECT_FALSE(has_agent_state());

  NotifyAgentConnected();
  EXPECT_TRUE(has_agent_state());

  NotifyAgentDisconnected();
  EXPECT_FALSE(has_agent_state());

  NotifyAgentConnected();
  ShutdownService();
  EXPECT_FALSE(has_agent_state());
}

// Each change the agent reports reaches the UI once; repeating a report is not
// news.
TEST_F(BraveVpnServiceImplTest, AgentReportsNotifyObserversOncePerChange) {
  CreateService();
  ConnectionStateRecorder recorder;
  recorder.Observe(service_.get());
  NotifyAgentConnected();

  ReportAgentConnectionState(mojom::VpnConnectionState::kConnecting);
  ReportAgentConnectionState(mojom::VpnConnectionState::kConnecting);
  ReportAgentConnectionState(mojom::VpnConnectionState::kConnected);
  recorder.FlushForTesting();

  EXPECT_THAT(recorder.states(),
              testing::ElementsAre(mojom::ConnectionState::CONNECTING,
                                   mojom::ConnectionState::CONNECTED));
}

// End to end, through the real client. The agent sends its state before it
// answers BindBrowserHost(), as the real one does, and the service has to get
// it once the session is announced: not before, and not never.
TEST_F(BraveVpnServiceImplTest, AgentReportSentBeforeBindReplyIsPublished) {
  CreateService();
  fake_agent_.set_bind_browser_host_result(std::nullopt);
  UpdateAgentConnection(mojom::PurchasedState::PURCHASED);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return fake_agent_.has_held_bind_browser_host_request();
  })) << "the fake agent was never asked for a host";

  fake_agent_.browser_endpoint()->OnConnectionStateChanged(
      mojom::VpnConnectionState::kConnected, std::nullopt);
  fake_agent_.AnswerHeldBindBrowserHostRequest(mojom::BindHostResult::kSuccess);

  ASSERT_TRUE(base::test::RunUntil([&] {
    return connection_state() == mojom::ConnectionState::CONNECTED;
  })) << "the agent's report never reached the service";

  // The agent exits, and takes what it reported with it.
  fake_agent_.set_transport_fails(true);
  fake_agent_.CloseAllConnections();
  ASSERT_TRUE(base::test::RunUntil([&] {
    return connection_state() == mojom::ConnectionState::DISCONNECTED;
  })) << "losing the agent left its report showing";
  EXPECT_FALSE(has_agent_state());
}

// A launch that never happened is terminal in effect: the handler also resets
// the client, so no retries are left to recover it.
TEST_F(BraveVpnServiceImplTest, LaunchFailureShowsConnectNoAgent) {
  CreateService();
  ASSERT_EQ(connection_state(), mojom::ConnectionState::DISCONNECTED);

  NotifyAgentLaunchFailed(AgentLauncher::LaunchError::kAppNotFound);

  EXPECT_EQ(connection_state(), mojom::ConnectionState::CONNECT_NO_AGENT);
  EXPECT_FALSE(service_->GetLastConnectionError().empty());
}

// Losing the subscription has to leave nothing behind: the agent connection
// and any error it reported both belong to a profile that no longer has a VPN.
TEST_F(BraveVpnServiceImplTest, LosingThePurchaseClearsConnectFailure) {
  CreateService();
  NotifyAgentConnectionFailed(AgentClient::Error::kServerUnreachable);
  ASSERT_EQ(connection_state(), mojom::ConnectionState::CONNECT_NO_AGENT);

  UpdateAgentConnection(mojom::PurchasedState::NOT_PURCHASED);

  EXPECT_EQ(connection_state(), mojom::ConnectionState::DISCONNECTED);
  EXPECT_TRUE(service_->GetLastConnectionError().empty());
}

// Every agent failure is an answer the UI may be waiting for, so each one fires
// OnAgentFailure(). The connection state event stays reserved for real changes:
// a repeated failure must not resend it.
TEST_F(BraveVpnServiceImplTest, AgentFailureNotifiesObservers) {
  CreateService();
  ConnectionStateRecorder recorder;
  recorder.Observe(service_.get());

  // Both events share the observer pipe and the failure is sent last, so
  // waiting for it means every earlier state change has been delivered.
  auto wait_for_failures = [&](size_t count) {
    return base::test::RunUntil(
        [&] { return recorder.agent_failures() >= count; });
  };

  NotifyAgentConnectionFailed(AgentClient::Error::kServerUnreachable);
  ASSERT_TRUE(wait_for_failures(1u));
  EXPECT_THAT(recorder.states(),
              testing::ElementsAre(mojom::ConnectionState::CONNECT_NO_AGENT));

  // Same state, same error: a failure event, but no state event.
  NotifyAgentConnectionFailed(AgentClient::Error::kServerUnreachable);
  ASSERT_TRUE(wait_for_failures(2u))
      << "a repeated connection failure was not reported";
  EXPECT_EQ(recorder.states().size(), 1u);

  // A new error is a state update, even though the state itself is the same.
  NotifyAgentLaunchFailed(AgentLauncher::LaunchError::kAppNotFound);
  ASSERT_TRUE(wait_for_failures(3u));
  EXPECT_EQ(recorder.states().size(), 2u);

  // A repeated launch failure behaves like a repeated connection failure.
  NotifyAgentLaunchFailed(AgentLauncher::LaunchError::kAppNotFound);
  ASSERT_TRUE(wait_for_failures(4u))
      << "a repeated launch failure was not reported";
  EXPECT_EQ(recorder.states().size(), 2u);
}

// A launch failure stops the retry loop, so the user's retry is the only way
// back. It must restart the client without touching the error: only a stable
// session proves the agent is healthy.
TEST_F(BraveVpnServiceImplTest, ReconnectToAgentRestartsStoppedClient) {
  CreateService();
  UpdateAgentConnection(mojom::PurchasedState::PURCHASED);
  NotifyAgentLaunchFailed(AgentLauncher::LaunchError::kAppNotFound);
  ASSERT_EQ(agent_client()->state(), AgentClient::State::kDisconnected);
  ASSERT_EQ(connection_state(), mojom::ConnectionState::CONNECT_NO_AGENT);

  service_->ReconnectToAgent();

  EXPECT_EQ(agent_client()->state(), AgentClient::State::kConnecting);
  EXPECT_EQ(connection_state(), mojom::ConnectionState::CONNECT_NO_AGENT);
  EXPECT_FALSE(service_->GetLastConnectionError().empty());
}

// The full recovery path exercised from the UI.
TEST_F(BraveVpnServiceImplTest, ReconnectToAgentRecoversAfterStableSession) {
  CreateService();
  UpdateAgentConnection(mojom::PurchasedState::PURCHASED);
  NotifyAgentLaunchFailed(AgentLauncher::LaunchError::kAppNotFound);
  ASSERT_EQ(connection_state(), mojom::ConnectionState::CONNECT_NO_AGENT);

  service_->ReconnectToAgent();

  ASSERT_TRUE(base::test::RunUntil([&] {
    return agent_client()->state() == AgentClient::State::kConnected;
  })) << "the fake agent never accepted the connection";

  NotifyAgentSessionStable();
  EXPECT_EQ(connection_state(), mojom::ConnectionState::DISCONNECTED);
  EXPECT_TRUE(service_->GetLastConnectionError().empty());
}

// The getters answer from what the agent reported last, and only while its
// session lasts.
TEST_F(BraveVpnServiceImplTest, AgentReportedSettingsLiveWithSession) {
  CreateService();
  NotifyAgentConnected();
  // A live session alone makes auto-reconnect and LAN traffic available.
  EXPECT_EQ(GetAutoReconnectState(), std::make_tuple(true, false));
  EXPECT_EQ(GetAllowLanTraffic(), std::make_tuple(true, false));

  ReportAgentRegionSelection(MakePickedSelection("de"));
  ReportAgentAutoReconnectState(true);
  ReportAgentSmartProxyRoutingState(true);
  ReportAgentAllowLanTrafficState(true);
  ReportAgentLastHostname(kTestHostname);
  EXPECT_EQ(GetAutoReconnectState(), std::make_tuple(true, true));
  EXPECT_TRUE(GetSmartProxyRoutingState());
  EXPECT_EQ(GetAllowLanTraffic(), std::make_tuple(true, true));
  EXPECT_EQ(std::get<2>(GetSupportData()), kTestHostname);
  {
    const mojom::RegionPtr region = GetSelectedRegion();
    ASSERT_TRUE(region);
    EXPECT_EQ(region->name, "de");
  }
  NotifyAgentDisconnected();
  ExpectAgentSettingsUnavailable();
}

TEST_F(BraveVpnServiceImplTest, AutoReconnectChangesNotifyObservers) {
  CreateService();
  ConnectionStateRecorder recorder;
  recorder.Observe(service_.get());
  NotifyAgentConnected();

  ReportAgentAutoReconnectState(true);
  ReportAgentAutoReconnectState(true);
  ReportAgentAutoReconnectState(false);
  recorder.FlushForTesting();

  EXPECT_THAT(recorder.auto_reconnect_states(),
              testing::ElementsAre(true, false));
}

TEST_F(BraveVpnServiceImplTest, SmartProxyRoutingChangesNotifyObservers) {
  CreateService();
  ConnectionStateRecorder recorder;
  recorder.Observe(service_.get());
  NotifyAgentConnected();

  ReportAgentSmartProxyRoutingState(true);
  ReportAgentSmartProxyRoutingState(true);
  ReportAgentSmartProxyRoutingState(false);
  recorder.FlushForTesting();

  EXPECT_THAT(recorder.smart_proxy_routing_states(),
              testing::ElementsAre(true, false));
}

TEST_F(BraveVpnServiceImplTest, AllowLanTrafficChangesNotifyObservers) {
  CreateService();
  ConnectionStateRecorder recorder;
  recorder.Observe(service_.get());
  NotifyAgentConnected();

  ReportAgentAllowLanTrafficState(true);
  ReportAgentAllowLanTrafficState(true);
  ReportAgentAllowLanTrafficState(false);
  recorder.FlushForTesting();

  EXPECT_THAT(recorder.allow_lan_traffic_states(),
              testing::ElementsAre(true, false));
}

// A declined request is answered with the unchanged value. Observers must hear
// about it, so a UI that switched the setting ahead of time can undo it.
TEST_F(BraveVpnServiceImplTest, DeclinedAutoReconnectNotifiesObservers) {
  CreateService();
  ConnectionStateRecorder recorder;
  recorder.Observe(service_.get());
  ASSERT_NO_FATAL_FAILURE(StartAgentSession());

  service_->EnableAutoReconnect(true);
  fake_agent_.FlushBrowserHostForTesting();
  ASSERT_THAT(fake_agent_.browser_host_calls(),
              testing::ElementsAre("SetAutoReconnectState(true)"));

  ReportAgentAutoReconnectState(false);
  recorder.FlushForTesting();

  EXPECT_THAT(recorder.auto_reconnect_states(), testing::ElementsAre(false));
  EXPECT_EQ(GetAutoReconnectState(), std::make_tuple(true, false));
}

TEST_F(BraveVpnServiceImplTest, DeclinedSmartProxyRoutingNotifiesObservers) {
  CreateService();
  ConnectionStateRecorder recorder;
  recorder.Observe(service_.get());
  ASSERT_NO_FATAL_FAILURE(StartAgentSession());

  service_->EnableSmartProxyRouting(true);
  fake_agent_.FlushBrowserHostForTesting();
  ASSERT_THAT(fake_agent_.browser_host_calls(),
              testing::ElementsAre("SetSmartProxyRoutingState(true)"));

  ReportAgentSmartProxyRoutingState(false);
  recorder.FlushForTesting();

  EXPECT_THAT(recorder.smart_proxy_routing_states(),
              testing::ElementsAre(false));
  EXPECT_FALSE(GetSmartProxyRoutingState());
}

TEST_F(BraveVpnServiceImplTest, DeclinedAllowLanTrafficNotifiesObservers) {
  CreateService();
  ConnectionStateRecorder recorder;
  recorder.Observe(service_.get());
  ASSERT_NO_FATAL_FAILURE(StartAgentSession());

  service_->AllowLanTraffic(true);
  fake_agent_.FlushBrowserHostForTesting();
  ASSERT_THAT(fake_agent_.browser_host_calls(),
              testing::ElementsAre("SetAllowLanTrafficState(true)"));

  ReportAgentAllowLanTrafficState(false);
  recorder.FlushForTesting();

  EXPECT_THAT(recorder.allow_lan_traffic_states(), testing::ElementsAre(false));
  EXPECT_EQ(GetAllowLanTraffic(), std::make_tuple(true, false));
}

TEST_F(BraveVpnServiceImplTest, AgentActionsReachAgent) {
  CreateService();
  ASSERT_NO_FATAL_FAILURE(StartAgentSession());

  service_->Connect();
  service_->Disconnect();
  service_->ResetConnectionState();
  service_->SetSelectedRegion(MakeUiRegion("de"));
  service_->ClearSelectedRegion();
  service_->EnableAutoReconnect(true);
  service_->EnableSmartProxyRouting(true);
  service_->AllowLanTraffic(false);
  fake_agent_.FlushBrowserHostForTesting();

  EXPECT_THAT(
      fake_agent_.browser_host_calls(),
      testing::ElementsAre(
          "Connect", "Disconnect", "ResetConnectionState", "SelectRegion(de)",
          "SelectRegionAutomatically", "SetAutoReconnectState(true)",
          "SetSmartProxyRoutingState(true)", "SetAllowLanTrafficState(false)"));
}

// Toggling stops a tunnel that is up or on its way up, and starts one
// otherwise.
TEST_F(BraveVpnServiceImplTest, ToggleConnectionFollowsConnectionState) {
  CreateService();
  ASSERT_NO_FATAL_FAILURE(StartAgentSession());

  for (const mojom::ConnectionState state :
       {mojom::ConnectionState::CONNECTED, mojom::ConnectionState::CONNECTING,
        mojom::ConnectionState::DISCONNECTED,
        mojom::ConnectionState::DISCONNECTING,
        mojom::ConnectionState::CONNECT_FAILED}) {
    SetConnectionState(state);
    service_->ToggleConnection();
  }
  fake_agent_.FlushBrowserHostForTesting();

  EXPECT_THAT(fake_agent_.browser_host_calls(),
              testing::ElementsAre("Disconnect", "Disconnect", "Connect",
                                   "Connect", "Connect"));
}

// The client can still hold a host after the service has let the session go,
// and nothing may be sent through it then.
TEST_F(BraveVpnServiceImplTest, AgentActionsNeedAnnouncedSession) {
  CreateService();
  ASSERT_NO_FATAL_FAILURE(StartAgentSession());

  NotifyAgentDisconnected();
  ASSERT_TRUE(agent_client()->browser_host());

  CallEveryAgentAction();
  fake_agent_.FlushBrowserHostForTesting();

  EXPECT_THAT(fake_agent_.browser_host_calls(), testing::IsEmpty());
}

// A session exists before the agent's first report arrives, and the UI can ask
// in between. The answer has to be an empty region.
TEST_F(BraveVpnServiceImplTest, SelectedRegionIsEmptyBeforeFirstReport) {
  CreateService();
  NotifyAgentConnected();

  EXPECT_TRUE(GetSelectedRegion().Equals(mojom::Region::New()));
}

TEST_F(BraveVpnServiceImplTest, AgentReportedRegionSelectionIsPublished) {
  CreateService();
  NotifyAgentConnected();

  ReportAgentRegionSelection(MakePickedSelection("de"));
  mojom::RegionPtr region = GetSelectedRegion();
  ASSERT_TRUE(region);
  EXPECT_EQ(region->name, "de");
  EXPECT_FALSE(region->is_automatic);

  ReportAgentRegionSelection(MakeAutomaticSelection("us"));
  region = GetSelectedRegion();
  ASSERT_TRUE(region);
  EXPECT_EQ(region->name, "us");
  EXPECT_TRUE(region->is_automatic);

  // Not resolved yet: an empty region that is still automatic.
  ReportAgentRegionSelection(MakeAutomaticSelection(std::nullopt));
  region = GetSelectedRegion();
  ASSERT_TRUE(region);
  EXPECT_TRUE(region->name.empty());
  EXPECT_TRUE(region->is_automatic);
}

TEST_F(BraveVpnServiceImplTest, RegionSelectionChangesNotifyObservers) {
  CreateService();
  ConnectionStateRecorder recorder;
  recorder.Observe(service_.get());
  NotifyAgentConnected();

  ReportAgentRegionSelection(MakePickedSelection("de"));
  ReportAgentRegionSelection(MakePickedSelection("de"));
  ReportAgentRegionSelection(MakeAutomaticSelection("de"));
  ReportAgentRegionSelection(MakeAutomaticSelection(std::nullopt));
  ReportAgentRegionSelection(MakeAutomaticSelection(std::nullopt));
  recorder.FlushForTesting();

  EXPECT_THAT(recorder.selected_regions(),
              testing::ElementsAre("de", "auto(de)", "auto()"));
}

// Selecting a region is a request: the agent may fall back to automatic
// selection instead, so what the service shows changes only when the agent
// reports the outcome.
TEST_F(BraveVpnServiceImplTest, SelectingRegionWaitsForAgentReport) {
  CreateService();
  ASSERT_NO_FATAL_FAILURE(StartAgentSession());

  service_->SetSelectedRegion(MakeUiRegion("de"));
  fake_agent_.FlushBrowserHostForTesting();
  ASSERT_THAT(fake_agent_.browser_host_calls(),
              testing::ElementsAre("SelectRegion(de)"));

  EXPECT_TRUE(GetSelectedRegion().Equals(mojom::Region::New()));
}

// End to end, through the real client: selections cross the pipe and reach the
// UI, including an unresolved automatic one, whose region is null.
TEST_F(BraveVpnServiceImplTest, AgentRegionSelectionReachesObservers) {
  CreateService();
  ConnectionStateRecorder recorder;
  recorder.Observe(service_.get());
  ASSERT_NO_FATAL_FAILURE(StartAgentSession());

  fake_agent_.browser_endpoint()->OnRegionSelectionChanged(
      MakeAutomaticSelection(std::nullopt));
  fake_agent_.browser_endpoint()->OnRegionSelectionChanged(
      MakePickedSelection("de"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return recorder.selected_regions().size() >= 2u;
  })) << "the agent's selections never reached the observer";

  EXPECT_THAT(recorder.selected_regions(),
              testing::ElementsAre("auto()", "de"));
  const mojom::RegionPtr region = GetSelectedRegion();
  ASSERT_TRUE(region);
  EXPECT_EQ(region->name, "de");
  EXPECT_FALSE(region->is_automatic);
}

TEST_F(BraveVpnServiceImplTest, AllRegionsComeFromAgent) {
  CreateService();
  ASSERT_NO_FATAL_FAILURE(StartAgentSession());

  std::vector<mojom::VpnRegionPtr> agent_regions;
  agent_regions.push_back(MakeAgentRegion("us"));
  agent_regions.push_back(MakeAgentRegion("de"));
  fake_agent_.set_all_regions(std::move(agent_regions));

  EXPECT_THAT(GetAllRegionNames(), testing::ElementsAre("us", "de"));
}

// A request the agent never answers still gets a reply once the agent goes
// away, so the UI isn't left waiting.
TEST_F(BraveVpnServiceImplTest, AllRegionsAreEmptyIfAgentExitsBeforeReplying) {
  CreateService();
  ASSERT_NO_FATAL_FAILURE(StartAgentSession());

  fake_agent_.set_all_regions(std::nullopt);

  base::test::TestFuture<std::vector<mojom::RegionPtr>> future;
  service_->GetAllRegions(future.GetCallback());
  ASSERT_TRUE(base::test::RunUntil([&] {
    return fake_agent_.has_held_get_all_regions_request();
  })) << "the fake agent was never asked for regions";

  fake_agent_.set_transport_fails(true);
  fake_agent_.CloseAllConnections();

  EXPECT_TRUE(future.Take().empty());
}

#endif  // BUILDFLAG(ENABLE_BRAVE_VPN_V2_APPS)

}  // namespace brave_vpn::v2
