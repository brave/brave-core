/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/app/v2/agent/browser_host_impl.h"

#include <utility>

namespace brave_vpn::v2 {

BrowserHostImpl::BrowserHostImpl(
    ConnectionManager& connection_manager,
    mojo::PendingRemote<mojom::BrowserEndpoint> browser_endpoint,
    mojo::PendingReceiver<mojom::BrowserHost> receiver,
    base::OnceClosure disconnect_handler)
    : ClientSessionBase(std::move(disconnect_handler)),
      connection_manager_(connection_manager),
      browser_endpoint_(std::move(browser_endpoint)),
      receiver_(this, std::move(receiver)) {
  browser_endpoint_.set_disconnect_handler(MakePipeDisconnectHandler());
  receiver_.set_disconnect_handler(MakePipeDisconnectHandler());
  connection_manager_observation_.Observe(&connection_manager);

  // The browser learns the current state without asking; every later change
  // follows through the corresponding observer callbacks.
  OnConnectionStateChanged(connection_manager_->connection_state(),
                           connection_manager_->error_message());
  OnRegionSelectionChanged(connection_manager_->region_selection());
  OnAutoReconnectStateChanged(connection_manager_->auto_reconnect_enabled());
  OnSmartProxyRoutingStateChanged(
      connection_manager_->smart_proxy_routing_enabled());
  OnAllowLanTrafficStateChanged(
      connection_manager_->allow_lan_traffic_enabled());
  OnLastHostnameChanged(connection_manager_->last_hostname());
}

BrowserHostImpl::~BrowserHostImpl() = default;

void BrowserHostImpl::Connect() {
  connection_manager_->Connect();
}

void BrowserHostImpl::Disconnect() {
  connection_manager_->Disconnect();
}

void BrowserHostImpl::ResetConnectionState() {
  connection_manager_->ResetConnectionState();
}

void BrowserHostImpl::GetAllRegions(GetAllRegionsCallback callback) {
  connection_manager_->GetAllRegions(std::move(callback));
}

void BrowserHostImpl::SelectRegion(const std::string& name) {
  connection_manager_->SelectRegion(name);
}

void BrowserHostImpl::SelectRegionAutomatically() {
  connection_manager_->SelectRegionAutomatically();
}

void BrowserHostImpl::SetAutoReconnectState(bool enable) {
  connection_manager_->SetAutoReconnectState(enable);
}

void BrowserHostImpl::SetSmartProxyRoutingState(bool enable) {
  connection_manager_->SetSmartProxyRoutingState(enable);
}

void BrowserHostImpl::SetAllowLanTrafficState(bool enable) {
  connection_manager_->SetAllowLanTrafficState(enable);
}

void BrowserHostImpl::OnConnectionStateChanged(
    mojom::VpnConnectionState state,
    std::optional<std::string> error_message) {
  browser_endpoint_->OnConnectionStateChanged(state, error_message);
}

void BrowserHostImpl::OnRegionSelectionChanged(
    const mojom::VpnRegionSelection& selection) {
  browser_endpoint_->OnRegionSelectionChanged(selection.Clone());
}

void BrowserHostImpl::OnAutoReconnectStateChanged(bool enabled) {
  browser_endpoint_->OnAutoReconnectStateChanged(enabled);
}

void BrowserHostImpl::OnSmartProxyRoutingStateChanged(bool enabled) {
  browser_endpoint_->OnSmartProxyRoutingStateChanged(enabled);
}

void BrowserHostImpl::OnAllowLanTrafficStateChanged(bool enabled) {
  browser_endpoint_->OnAllowLanTrafficStateChanged(enabled);
}

void BrowserHostImpl::OnLastHostnameChanged(const std::string& hostname) {
  browser_endpoint_->OnLastHostnameChanged(hostname);
}

}  // namespace brave_vpn::v2
