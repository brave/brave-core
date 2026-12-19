/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_BRAVE_CONTENT_BROWSER_CLIENT_H_
#define BRAVE_BROWSER_BRAVE_CONTENT_BROWSER_CLIENT_H_

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/memory/scoped_refptr.h"
#include "brave/browser/net/resource_context_data.h"
#include "brave/components/local_ai/buildflags/buildflags.h"
#include "build/build_config.h"
#include "chrome/browser/chrome_content_browser_client.h"
#include "content/public/browser/browser_thread.h"
#include "content/public/browser/content_browser_client.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "services/metrics/public/cpp/ukm_source_id.h"
#include "third_party/blink/public/mojom/loader/referrer.mojom.h"
#include "ui/base/mojom/window_open_disposition.mojom-forward.h"
#include "url/origin.h"

class BraveBluetoothDelegate;
class PrefChangeRegistrar;
class BraveHidDelegate;

namespace content {
class BrowserContext;
class NavigationThrottleRegistry;
class RenderProcessHost;
class StoragePartitionConfig;
}  // namespace content

namespace blink {
class AssociatedInterfaceRegistry;
}  // namespace blink
namespace web_pref {
struct WebPreferences;
}  // namespace web_pref

template <template <typename> class T>
class BraveProxyingWebSocket;

class BraveContentBrowserClient : public ChromeContentBrowserClient {
 public:
  BraveContentBrowserClient();
  BraveContentBrowserClient(const BraveContentBrowserClient&) = delete;
  BraveContentBrowserClient& operator=(const BraveContentBrowserClient&) =
      delete;
  ~BraveContentBrowserClient() override;

  // Overridden from ChromeContentBrowserClient:
  std::unique_ptr<content::BrowserMainParts> CreateBrowserMainParts(
      bool is_integration_test) override;
  bool AreIsolatedWebAppsEnabled(
      content::BrowserContext* browser_context) override;
  void BrowserURLHandlerCreated(content::BrowserURLHandler* handler) override;
  void RenderProcessWillLaunch(content::RenderProcessHost* host) override;
  void RegisterAssociatedInterfaceBindersForRenderFrameHost(
      content::RenderFrameHost& render_frame_host,
      blink::AssociatedInterfaceRegistry& associated_registry) override;

  void RegisterTrustedWebUIInterfaceBrokers(
      content::WebUIBrowserInterfaceBrokerRegistry& registry) override;
  void RegisterUntrustedWebUIInterfaceBrokers(
      content::WebUIBrowserInterfaceBrokerRegistry& registry) override;

  bool HandleExternalProtocol(
      const GURL& url,
      content::WebContents::Getter web_contents_getter,
      content::FrameTreeNodeId frame_tree_node_id,
      content::NavigationUIData* navigation_data,
      bool is_primary_main_frame,
      bool is_in_fenced_frame_tree,
      network::mojom::WebSandboxFlags sandbox_flags,
      ui::PageTransition page_transition,
      bool has_user_gesture,
      const std::optional<url::Origin>& initiating_origin,
      content::RenderFrameHost* initiator_document,
      const net::IsolationInfo& isolation_info,
      mojo::PendingRemote<network::mojom::URLLoaderFactory>* out_factory)
      override;

  std::optional<base::UnguessableToken> GetEphemeralStorageToken(
      content::RenderFrameHost* render_frame_host,
      const url::Origin& origin) override;

  brave_shields::mojom::ShieldsSettingsPtr WorkerGetBraveShieldSettings(
      const GURL& url,
      content::BrowserContext* browser_context,
      const content::StoragePartitionConfig* storage_partition_config) override;

#if BUILDFLAG(ENABLE_LOCAL_AI)
  mojo::PendingRemote<local_ai::mojom::AsrSession> GetAsrSession() override;
#endif

  std::unique_ptr<optimization_guide::ModelBrokerClient>
  CreateModelBrokerClient(content::BrowserContext* browser_context) override;

  void RegisterBrowserInterfaceBindersForFrame(
      content::RenderFrameHost* render_frame_host,
      mojo::BinderMapWithContext<content::RenderFrameHost*>* map) override;

  void AppendExtraCommandLineSwitches(base::CommandLine* command_line,
                                      int child_process_id) override;

  bool IsJitDisabledForSite(content::BrowserContext* browser_context,
                            const GURL& site_url) override;

  std::vector<std::unique_ptr<blink::URLLoaderThrottle>>
  CreateURLLoaderThrottles(
      const network::ResourceRequest& request,
      content::BrowserContext* browser_context,
      const base::RepeatingCallback<content::WebContents*()>& wc_getter,
      content::NavigationUIData* navigation_ui_data,
      content::FrameTreeNodeId frame_tree_node_id,
      std::optional<int64_t> navigation_id) override;

  std::vector<std::unique_ptr<blink::URLLoaderThrottle>>
  CreateURLLoaderThrottlesForKeepAlive(
      content::BrowserContext* browser_context,
      content::FrameTreeNodeId frame_tree_node_id) override;

  void WillCreateURLLoaderFactory(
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
      bool is_for_network_service) override;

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
      const base::SupportsUserData::Data* worker_context) override;

  content::ContentBrowserClient::WebSocketOptions GetWebSocketOptions(
      content::RenderFrameHost* frame) override;

  bool WillInterceptWebSocket(
      content::RenderFrameHost* frame,
      content::BrowserContext* browser_context) override;

  void WillCreateWebTransport(
      int process_id,
      int frame_routing_id,
      const GURL& url,
      const url::Origin& initiator_origin,
      mojo::PendingRemote<network::mojom::WebTransportHandshakeClient>
          handshake_client,
      WillCreateWebTransportCallback callback) override;

  void ConfigureNetworkContextParams(
      content::BrowserContext* context,
      bool in_memory,
      const base::FilePath& relative_partition_path,
      network::mojom::NetworkContextParams* network_context_params,
      cert_verifier::mojom::CertVerifierCreationParams*
          cert_verifier_creation_params) override;

  // Brave-only CreateWebSocket sibling injected via chromium_src. Unlike
  // upstream CreateWebSocket, it also receives the initiator renderer's
  // `process_id` and `initiator_origin` so frameless SharedWorker and
  // ServiceWorker handshakes (crbug.com/40195467) can still resolve the
  // BrowserContext and per-site Shields settings.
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
      const base::SupportsUserData::Data* worker_context) override;

  void MaybeHideReferrer(content::BrowserContext* browser_context,
                         const GURL& request_url,
                         const GURL& document_url,
                         blink::mojom::ReferrerPtr* referrer) override;

  std::unique_ptr<base::SupportsUserData::Data> CaptureWorkerContext(
      content::RenderFrameHost* creator) override;

  std::optional<std::string> SerializeWorkerContext(
      const base::SupportsUserData::Data* context) override;
  std::unique_ptr<base::SupportsUserData::Data> RestoreWorkerContext(
      const std::optional<std::string>& serialized) override;

  void OnNavigationCreated(
      content::NavigationHandle& navigation,
      content::RenderFrameHost& current_frame_host) override;

  bool IsHandledURL(const GURL& url) override;

  std::optional<GURL> GetEffectiveURL(content::BrowserContext* browser_context,
                                      const GURL& url) override;
  static bool HandleURLOverrideRewrite(
      GURL* url,
      content::BrowserContext* browser_context);
  void CreateThrottlesForNavigation(
      content::NavigationThrottleRegistry& registry) override;
  void CreateThrottlesForCommitWithoutUrlLoader(
      content::NavigationThrottleRegistry& registry) override;
  std::vector<url::Origin> GetOriginsRequiringDedicatedProcess() override;
  // We use this for the Google Sign-In feature
  bool CanCreateWindow(content::RenderFrameHost* opener,
                       const GURL& opener_url,
                       const GURL& opener_top_level_frame_url,
                       const url::Origin& source_origin,
                       content::mojom::WindowContainerType container_type,
                       const GURL& target_url,
                       const content::Referrer& referrer,
                       const std::string& frame_name,
                       ui::mojom::WindowOpenDisposition disposition,
                       const blink::mojom::WindowFeatures& features,
                       bool user_gesture,
                       bool opener_suppressed,
                       bool* no_javascript_access) override;

  void RegisterAssociatedInterfaceBindersForServiceWorker(
      const content::ServiceWorkerVersionBaseInfo& service_worker_version_info,
      blink::AssociatedInterfaceRegistry& associated_registry) override;

  bool OverrideWebPreferencesAfterNavigation(
      content::WebContents* web_contents,
      content::SiteInstance& main_frame_site,
      blink::web_pref::WebPreferences* prefs) override;

  void OverrideWebPreferences(content::WebContents* web_contents,
                              content::SiteInstance& main_frame_site,
                              blink::web_pref::WebPreferences* prefs) override;
  blink::UserAgentMetadata GetUserAgentMetadata() override;

  std::optional<GURL> SanitizeURL(content::RenderFrameHost* render_frame_host,
                                  const GURL& url) override;

  bool IsWindowsRecallDisabled() override;

  bool ShouldInheritStoragePartition(
      const content::StoragePartitionConfig& partition_config) const override;

  bool ShouldUseDefaultHostZoomMapForStoragePartition(
      const content::StoragePartitionConfig& partition_config) const override;

  bool AllowSignedExchange(content::BrowserContext* context) override;

#if BUILDFLAG(IS_ANDROID)
  void GetAdditionalMappedFilesForChildProcess(
      const base::CommandLine& command_line,
      int child_process_id,
      content::PosixFileDescriptorInfo* mappings) override;
  bool IsFileAccessAllowed(const base::FilePath& path,
                           const base::FilePath& absolute_path,
                           const base::FilePath& profile_path) override;
#endif

#if !BUILDFLAG(IS_ANDROID)
  content::HidDelegate* GetHidDelegate() override;
#endif

  content::BluetoothDelegate* GetBluetoothDelegate() override;

 private:
  void OnAllowGoogleAuthChanged();

  template <template <typename> class T>
  void CreateChromeWebSocket(
      content::RenderFrameHost* frame,
      content::BrowserContext* browser_context,
      const GURL& url,
      const net::SiteForCookies& site_for_cookies,
      const std::optional<std::string>& user_agent,
      mojo::PendingRemote<network::mojom::WebSocketHandshakeClient>
          handshake_client,
      content::ContentBrowserClient::WebSocketOptions options,
      BraveProxyingWebSocket<T>* proxy);

  std::unique_ptr<PrefChangeRegistrar, content::BrowserThread::DeleteOnUIThread>
      pref_change_registrar_;

#if !BUILDFLAG(IS_ANDROID)
  std::unique_ptr<BraveHidDelegate> brave_hid_delegate_;
#endif
  std::unique_ptr<BraveBluetoothDelegate> bluetooth_delegate_;
};

#endif  // BRAVE_BROWSER_BRAVE_CONTENT_BROWSER_CLIENT_H_
