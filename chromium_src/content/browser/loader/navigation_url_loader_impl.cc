/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "content/public/browser/web_ui_url_loader_factory.h"
#include "content/public/browser/webui_config.h"
#include "content/public/browser/webui_config_map.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "services/network/public/mojom/url_loader_factory.mojom.h"
#include "url/gurl.h"

namespace content {

class BrowserContext;
class FrameTreeNode;

// Brave lets a chrome-untrusted:// WebUI serve its own pages from a service
// worker (see brave/docs/webui_service_workers.md). Upstream, WebUI
// navigations take a shortcut in NavigationURLLoaderImpl::Start() that loads
// them straight from the WebUI data source and skips every interceptor, so a
// service worker never sees them. The rewrite of this file
// (brave/rewrite/content/browser/loader/navigation_url_loader_impl.cc.yaml)
// makes two changes, calling ShouldInterceptWebUINavigation() and
// MaybeCreateWebUILoaderFactory():
//
// - Start() skips that shortcut for a host whose WebUIConfig opts in, so the
//   navigation reaches the service worker interceptor.
// - CreateTerminalNonNetworkLoaderFactory() can return a WebUI factory. A
//   navigation that has left the shortcut ends up there when its service
//   worker doesn't answer, and upstream has no WebUI factory there, so without
//   this the page would fail to load.
//
// Neither change has to consider redirects: Brave's
// ChildProcessSecurityPolicyImpl::CanRedirectToURL() refuses every redirect to
// a WebUI URL.
//
// Both functions are declared before the upstream source, which calls them.
// MaybeCreateWebUILoaderFactory() is defined after it because it needs
// upstream's types.

namespace {

// Whether |url| is a WebUI that has asked to be reachable by a service worker,
// and so must not take the shortcut in NavigationURLLoaderImpl::Start() that
// loads WebUI without consulting any interceptor.
bool ShouldInterceptWebUINavigation(BrowserContext* browser_context,
                                    const GURL& url) {
  WebUIConfig* config =
      WebUIConfigMap::GetInstance().GetConfig(browser_context, url);
  return config && config->ShouldInterceptNavigationsWithServiceWorker();
}

// Returns the WebUI factory that CreateTerminalNonNetworkLoaderFactory() uses
// for |url|, or null to leave |url| to upstream's factories. Only opted-in
// hosts get one. Start() also sends PDF navigations of WebUI URLs this way, and
// those get none, as upstream.
mojo::PendingRemote<network::mojom::URLLoaderFactory>
MaybeCreateWebUILoaderFactory(WebUIURLLoaderFactoryPasskey::PassKey pass_key,
                              FrameTreeNode* frame_tree_node,
                              const GURL& url);

}  // namespace

}  // namespace content

#include <content/browser/loader/navigation_url_loader_impl.cc>

namespace content {
namespace {

mojo::PendingRemote<network::mojom::URLLoaderFactory>
MaybeCreateWebUILoaderFactory(WebUIURLLoaderFactoryPasskey::PassKey pass_key,
                              FrameTreeNode* frame_tree_node,
                              const GURL& url) {
  // Only chrome:// and chrome-untrusted:// URLs have a WebUIConfig, so this
  // also turns away every other scheme.
  RenderFrameHostImpl* frame = frame_tree_node->current_frame_host();
  if (!ShouldInterceptWebUINavigation(frame->GetBrowserContext(), url)) {
    return {};
  }
  // The factory is then cached for the rest of the navigation. That's safe
  // because the navigation can't be redirected to another WebUI URL.
  return CreateWebUIURLLoaderFactoryWithoutOriginLock(
      pass_key, frame, url.GetScheme(), /*allowed_hosts=*/{});
}

}  // namespace
}  // namespace content
