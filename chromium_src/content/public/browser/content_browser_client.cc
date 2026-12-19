/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "base/debug/dump_without_crashing.h"

#include <content/public/browser/content_browser_client.cc>

namespace content {

std::string ContentBrowserClient::GetEffectiveUserAgent(
    BrowserContext* browser_context,
    const GURL& url) {
  return std::string();
}

std::optional<base::UnguessableToken>
ContentBrowserClient::GetEphemeralStorageToken(
    RenderFrameHost* render_frame_host,
    const url::Origin& origin) {
  return std::nullopt;
}

brave_shields::mojom::ShieldsSettingsPtr
ContentBrowserClient::WorkerGetBraveShieldSettings(
    const GURL& url,
    BrowserContext* browser_context,
    const StoragePartitionConfig* storage_partition_config) {
  // BraveContentBrowserClient should implement this. It's possible this is
  // reached somehow, add dumps to see if it's true.
  base::debug::DumpWithoutCrashing();
  return brave_shields::mojom::ShieldsSettingsPtr();
}

void ContentBrowserClient::WillCreateURLLoaderFactoryWithContext(
    BrowserContext* browser_context,
    RenderFrameHost* frame,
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
    NavigationHandle* /*committing_document*/,
    const base::SupportsUserData::Data* /*worker_context*/) {
  WillCreateURLLoaderFactory(
      browser_context, frame, render_process_id, type, request_initiator,
      isolation_info, navigation_id, ukm_source_id, factory_builder,
      header_client, bypass_redirect_checks, disable_secure_dns,
      factory_override, std::move(navigation_response_task_runner),
      is_for_network_service);
}

std::unique_ptr<base::SupportsUserData::Data>
ContentBrowserClient::CaptureWorkerContext(RenderFrameHost* creator) {
  return nullptr;
}

std::optional<std::string> ContentBrowserClient::SerializeWorkerContext(
    const base::SupportsUserData::Data* context) {
  return std::nullopt;
}

std::unique_ptr<base::SupportsUserData::Data>
ContentBrowserClient::RestoreWorkerContext(
    const std::optional<std::string>& serialized) {
  return nullptr;
}

void ContentBrowserClient::OnNavigationCreated(
    NavigationHandle& navigation,
    RenderFrameHost& current_frame_host) {}

void ContentBrowserClient::CreateWebSocketWithFrameId(
    RenderFrameHost* frame,
    WebSocketFactory factory,
    const GURL& url,
    const net::SiteForCookies& site_for_cookies,
    const std::optional<std::string>& user_agent,
    mojo::PendingRemote<network::mojom::WebSocketHandshakeClient>
        handshake_client,
    WebSocketOptions options,
    int /*process_id*/,
    const url::Origin& /*initiator_origin*/,
    const net::IsolationInfo& /*isolation_info*/,
    const base::SupportsUserData::Data* /*worker_context*/) {
  // The frameless SharedWorker/ServiceWorker context (crbug.com/40195467) is
  // only consumed by the Brave override; the default path ignores it and
  // forwards to the regular CreateWebSocket.
  CreateWebSocket(frame, std::move(factory), url, site_for_cookies, user_agent,
                  std::move(handshake_client), std::move(options));
}

std::optional<GURL> ContentBrowserClient::SanitizeURL(content::RenderFrameHost*,
                                                      const GURL& url) {
  return std::nullopt;
}

bool ContentBrowserClient::IsWindowsRecallDisabled() {
  return false;
}

bool ContentBrowserClient::ShouldInheritStoragePartition(
    const content::StoragePartitionConfig& partition_config) const {
  return false;
}

bool ContentBrowserClient::ShouldUseDefaultHostZoomMapForStoragePartition(
    const content::StoragePartitionConfig& partition_config) const {
  return false;
}

mojo::PendingRemote<local_ai::mojom::AsrSession>
ContentBrowserClient::GetAsrSession() {
  return {};
}

}  // namespace content
