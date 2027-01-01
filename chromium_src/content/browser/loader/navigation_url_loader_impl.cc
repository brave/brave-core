/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "content/public/browser/web_ui_url_loader_factory.h"
#include "content/public/browser/webui_config.h"
#include "content/public/browser/webui_config_map.h"
#include "content/public/common/url_constants.h"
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
// makes two changes, calling the functions below:
//
// - Start() skips that shortcut for a chrome-untrusted:// host whose
//   WebUIConfig opts in (see ShouldInterceptWebUINavigation()), so the
//   navigation reaches the service worker interceptor.
// - CreateTerminalNonNetworkLoaderFactory() can return a WebUI factory (see
//   MaybeCreateWebUILoaderFactory()). A navigation that has left the shortcut
//   ends up there when its service worker doesn't answer, and upstream has no
//   WebUI factory there, so without this the page would fail to load.
//
// The functions are declared before the upstream source, which calls them.
// MaybeCreateWebUILoaderFactory() is defined after it because it needs
// upstream's types.

namespace {

// Whether |url| is a WebUI that has asked to be reachable by a service worker,
// and so must not take the shortcut in NavigationURLLoaderImpl::Start() that
// loads WebUI without consulting any interceptor.
//
// Only chrome-untrusted:// can opt in. A chrome:// page has WebUI bindings, so
// it always keeps the shortcut, whatever its config asks for.
bool ShouldInterceptWebUINavigation(BrowserContext* browser_context,
                                    const GURL& url) {
  if (!url.SchemeIs(kChromeUIUntrustedScheme)) {
    return false;
  }
  WebUIConfig* config =
      WebUIConfigMap::GetInstance().GetConfig(browser_context, url);
  return config && config->ShouldInterceptNavigationsWithServiceWorker();
}

// Returns the WebUI factory that CreateTerminalNonNetworkLoaderFactory() uses
// for |url|, or null to leave |url| to upstream's factories.
//
// It loads privileged pages, so it serves only what the shortcut would have:
// an opted-in host, at the URL the navigation started at. Never offer it after
// a redirect. Upstream never follows a redirect into WebUI, because
// IsSafeRedirectTarget() rejects every WebUI URL, so a redirect only gets here
// when that check was bypassed.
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
  if (!url.SchemeIs(kChromeUIUntrustedScheme)) {
    return {};
  }
  NavigationRequest* navigation_request = frame_tree_node->navigation_request();
  if (!navigation_request || navigation_request->WasServerRedirect()) {
    return {};
  }
  RenderFrameHostImpl* frame = frame_tree_node->current_frame_host();
  if (!ShouldInterceptWebUINavigation(frame->GetBrowserContext(), url)) {
    return {};
  }
  // The factory is then cached for the rest of the navigation, which is safe
  // because a WebUI response never redirects.
  return CreateWebUIURLLoaderFactoryWithoutOriginLock(
      pass_key, frame, kChromeUIUntrustedScheme, /*allowed_hosts=*/{});
}

}  // namespace
}  // namespace content
