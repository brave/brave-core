/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_VPN_BROWSER_V2_BRAVE_VPN_SERVICE_IMPL_H_
#define BRAVE_COMPONENTS_BRAVE_VPN_BROWSER_V2_BRAVE_VPN_SERVICE_IMPL_H_

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "brave/components/brave_vpn/browser/brave_vpn_service.h"
#include "brave/components/brave_vpn/browser/v2/skus_service_client.h"
#include "brave/components/brave_vpn/common/buildflags/buildflags.h"
#include "brave/components/brave_vpn/common/mojom/browser_agent.mojom-forward.h"
#include "build/build_config.h"

#if BUILDFLAG(ENABLE_BRAVE_VPN_V2_APPS)
#include "brave/components/brave_vpn/browser/v2/agent/agent_client.h"
#include "brave/components/brave_vpn/browser/v2/agent/agent_launcher.h"
#include "brave/components/brave_vpn/browser/v2/agent/agent_setting.h"
#include "brave/components/brave_vpn/common/mojom/browser_agent.mojom.h"
#endif  // BUILDFLAG(ENABLE_BRAVE_VPN_V2_APPS)

namespace misc_metrics {
class UptimeMonitor;
}  // namespace misc_metrics

namespace network {
class SharedURLLoaderFactory;
}  // namespace network

class PrefService;

namespace brave_vpn::v2 {

class BraveVpnApiClient;
class MetricsReporter;
class PurchasedStateManager;

class BraveVpnServiceImpl : public BraveVpnService
#if BUILDFLAG(ENABLE_BRAVE_VPN_V2_APPS)
    ,
                            public AgentClient::Observer,
                            public mojom::BrowserEndpoint
#endif  // BUILDFLAG(ENABLE_BRAVE_VPN_V2_APPS)
{
 public:
  BraveVpnServiceImpl(
      PrefService* local_prefs,
      PrefService* profile_prefs,
      base::WeakPtr<misc_metrics::UptimeMonitor> uptime_monitor,
      scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory,
      GetSkusServiceCallback skus_service_getter);
  ~BraveVpnServiceImpl() override;

  BraveVpnServiceImpl(const BraveVpnServiceImpl&) = delete;
  BraveVpnServiceImpl& operator=(const BraveVpnServiceImpl&) = delete;

  // BraveVpnService overrides:
  // Implementation of public interface exposed to other components.
  bool IsBraveVPNEnabled() const override;
  bool IsPurchased() const override;
  void ReloadPurchasedState() override;
  std::string GetCurrentEnvironment() const override;

  // mojom::ServiceHandler overrides:
  void GetPurchasedState(GetPurchasedStateCallback callback) override;
  void LoadPurchasedState(const std::string& domain) override;
  void GetAllRegions(GetAllRegionsCallback callback) override;

#if !BUILDFLAG(IS_ANDROID)
  // BraveVpnService overrides:
  bool IsConnected() const override;
  void ToggleConnection() override;
  mojom::ConnectionState GetConnectionState() const override;
  std::string GetLastConnectionError() const override;
  void RecordWidgetUsageMetrics(bool new_usage) override;

  // mojom::ServiceHandler overrides:
  void GetConnectionState(GetConnectionStateCallback callback) override;
  void Connect() override;
  void Disconnect() override;
  void GetSelectedRegion(GetSelectedRegionCallback callback) override;
  void SetSelectedRegion(mojom::RegionPtr region) override;
  void ClearSelectedRegion() override;
  void GetProductUrls(GetProductUrlsCallback callback) override;
  void CreateSupportTicket(const std::string& email,
                           const std::string& subject,
                           const std::string& body,
                           CreateSupportTicketCallback callback) override;
  void GetSupportData(GetSupportDataCallback callback) override;
  void ResetConnectionState() override;
  void EnableAutoReconnect(bool enable) override;
  void GetAutoReconnectState(GetAutoReconnectStateCallback callback) override;
  void EnableSmartProxyRouting(bool enable) override;
  void GetSmartProxyRoutingState(
      GetSmartProxyRoutingStateCallback callback) override;
  void AllowLanTraffic(bool allow) override;
  void GetAllowLanTraffic(GetAllowLanTrafficCallback callback) override;
  void ReconnectToAgent() override;
#else   // !BUILDFLAG(IS_ANDROID)
  // mojom::ServiceHandler overrides:
  void GetPurchaseToken(GetPurchaseTokenCallback callback) override;

  // Implementation of public interface for Android native worker.
  void GetTimezonesForRegions(ResponseCallback callback) override;
  void GetHostnamesForRegion(ResponseCallback callback,
                             const std::string& region,
                             const std::string& region_precision) override;
  void GetIKEv2ProfileCredentials(ResponseCallback callback,
                                  const std::string& subscriber_credential,
                                  const std::string& hostname) override;
  void GetWireguardProfileCredentials(ResponseCallback callback,
                                      const std::string& subscriber_credential,
                                      const std::string& public_key,
                                      const std::string& hostname) override;
  void VerifyCredentials(ResponseCallback callback,
                         const std::string& hostname,
                         const std::string& client_id,
                         const std::string& subscriber_credential,
                         const std::string& api_auth_token) override;
  void InvalidateCredentials(ResponseCallback callback,
                             const std::string& hostname,
                             const std::string& client_id,
                             const std::string& subscriber_credential,
                             const std::string& api_auth_token) override;
  void VerifyPurchaseToken(ResponseCallback callback,
                           const std::string& purchase_token,
                           const std::string& product_id,
                           const std::string& product_type,
                           const std::string& bundle_id) override;
  void GetSubscriberCredential(ResponseCallback callback,
                               const std::string& product_type,
                               const std::string& product_id,
                               const std::string& validation_method,
                               const std::string& purchase_token,
                               const std::string& bundle_id) override;
  void GetSubscriberCredentialV12(ResponseCallback callback) override;
  void RecordAllMetrics() override;
  void RecordAndroidBackgroundP3A(int64_t session_start_time_ms,
                                  int64_t session_end_time_ms) override;
#endif  // !BUILDFLAG(IS_ANDROID)

 private:
  friend class BraveVpnServiceImplTest;

  // KeyedService overrides:
  void Shutdown() override;

#if BUILDFLAG(ENABLE_BRAVE_VPN_V2_APPS)
  // What the agent last reported through BrowserEndpoint. Lives exactly as long
  // as an agent session, created in OnAgentConnected() and dropped in
  // OnAgentDisconnected(), so nothing one session reported can outlast it. The
  // agent sends the current value of everything as soon as a session is up;
  // the initializers only cover the moment before that.
  struct AgentState {
    AgentState();
    ~AgentState();

    mojom::VpnConnectionState connection_state =
        mojom::VpnConnectionState::kDisconnected;
    std::string connection_error;
    mojom::RegionPtr selected_region = mojom::Region::New();
    AgentSetting auto_reconnect;
    AgentSetting smart_proxy_routing;
    AgentSetting allow_lan_traffic;
    std::string last_hostname;
  };

  // Brings the agent connection in line with |state|. The subscription is what
  // decides whether this profile has any business holding a connection, so this
  // is the one place that opens or drops one.
  void UpdateAgentConnection(mojom::PurchasedState state);

  // AgentClient::Observer overrides:
  void OnAgentConnected() override;
  void OnAgentSessionStable() override;
  void OnAgentDisconnected() override;
  void OnAgentNotRunning() override;
  void OnAgentConnectionFailed(AgentClient::Error error) override;

  // Called when the agent process fails to launch.
  void OnAgentLaunchFailed(AgentLauncher::LaunchError error);

  // mojom::BrowserEndpoint overrides:
  void OnConnectionStateChanged(
      mojom::VpnConnectionState state,
      const std::optional<std::string>& error_message) override;
  void OnRegionSelectionChanged(
      mojom::VpnRegionSelectionPtr selection) override;
  void OnAutoReconnectStateChanged(bool enabled) override;
  void OnSmartProxyRoutingStateChanged(bool enabled) override;
  void OnAllowLanTrafficStateChanged(bool enabled) override;
  void OnLastHostnameChanged(const std::string& hostname) override;

  // Makes the connection state the agent last reported this service's own.
  // Needs an agent session.
  void UpdateConnectionStateFromAgent();
#endif  // BUILDFLAG(ENABLE_BRAVE_VPN_V2_APPS)

#if !BUILDFLAG(IS_ANDROID)
  // Returns the authenticated agent's API surface if available, or nullptr
  // otherwise.
  mojom::BrowserHost* GetConnectedBrowserHost();

  // Called by the agent or internal components to update the connection state.
  // An optional connection error string updates VPN's last connection error.
  // Does nothing when neither the state nor the error change.
  void UpdateConnectionState(
      mojom::ConnectionState state,
      std::optional<std::string> connection_error = std::nullopt);

  // BraveVpnService overrides:
  void SetConnectionStateForTesting(mojom::ConnectionState state) override;
  void SetPurchasedStateForTesting(const std::string& env,
                                   mojom::PurchasedState state) override;
#endif  // !BUILDFLAG(IS_ANDROID)

  void OnPurchasedStateChanged(mojom::PurchasedState state,
                               std::optional<std::string> description);

  const raw_ref<PrefService> profile_prefs_;
  std::unique_ptr<BraveVpnApiClient> api_client_;
  std::unique_ptr<SkusServiceClient> skus_client_;
#if BUILDFLAG(ENABLE_BRAVE_VPN_V2_APPS)
  std::unique_ptr<AgentClient> agent_client_;
  std::unique_ptr<AgentLauncher> agent_launcher_;
  std::optional<AgentState> agent_state_;
#endif  // BUILDFLAG(ENABLE_BRAVE_VPN_V2_APPS)
  std::unique_ptr<MetricsReporter> metrics_reporter_;
  std::unique_ptr<PurchasedStateManager> purchased_state_manager_;
#if !BUILDFLAG(IS_ANDROID)
  mojom::ConnectionState connection_state_ =
      mojom::ConnectionState::DISCONNECTED;
  std::string last_connection_error_;
#endif  // !BUILDFLAG(IS_ANDROID)
  base::WeakPtrFactory<BraveVpnServiceImpl> weak_factory_{this};
};

}  // namespace brave_vpn::v2

#endif  // BRAVE_COMPONENTS_BRAVE_VPN_BROWSER_V2_BRAVE_VPN_SERVICE_IMPL_H_
