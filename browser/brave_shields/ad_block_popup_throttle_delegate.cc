// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/brave_shields/ad_block_popup_throttle_delegate.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "base/memory/scoped_refptr.h"
#include "brave/browser/brave_shields/brave_shields_web_contents_observer.h"
#include "brave/components/brave_shields/core/common/brave_shield_constants.h"
#include "build/build_config.h"
#include "chrome/browser/ui/blocked_content/blocked_window_params.h"
#include "chrome/browser/ui/blocked_content/chrome_popup_navigation_delegate.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "components/blocked_content/popup_blocker.h"
#include "components/blocked_content/popup_blocker_tab_helper.h"
#include "content/public/browser/global_routing_id.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/weak_document_ptr.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/referrer.h"
#include "net/http/http_request_headers.h"
#include "net/http/http_util.h"
#include "services/network/public/cpp/data_element.h"
#include "services/network/public/cpp/resource_request_body.h"
#include "third_party/blink/public/mojom/window_features/window_features.mojom.h"
#include "ui/base/window_open_disposition.h"
#include "url/gurl.h"
#include "url/origin.h"

#if BUILDFLAG(IS_ANDROID)
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "components/tabs/public/tab_interface.h"
#endif

namespace brave_shields {

namespace {

content::RenderFrameHost* ActiveOpener(const content::WeakDocumentPtr& opener) {
  auto* frame = opener.AsRenderFrameHostIfValid();
  return frame && frame->IsActive() && frame->IsRenderFrameLive() ? frame
                                                                  : nullptr;
}

// Chromium clears the tab's list on a main-frame commit, but the opening
// document may be in a subframe that has since navigated or been removed.
class PopupRetryDelegate final : public ChromePopupNavigationDelegate {
 public:
  PopupRetryDelegate(NavigateParams params, content::WeakDocumentPtr opener)
      : ChromePopupNavigationDelegate(std::move(params)),
        opener_(std::move(opener)) {}

  NavigateResult NavigateWithGesture(
      const blink::mojom::WindowFeatures& features,
      std::optional<WindowOpenDisposition> disposition) override {
    if (!ActiveOpener(opener_)) {
      return {};
    }
#if BUILDFLAG(IS_ANDROID)
    // TabModelJniBridge::HandlePopupNavigation drops the referrer and its
    // policy. Use the native tab navigator for these user-requested retries.
    auto* params = nav_params();
    auto* tab =
        tabs::TabInterface::MaybeGetFromContents(params->source_contents);
    if (!tab || !tab->GetBrowserWindowInterface()) {
      return {};
    }
    params->user_gesture = true;
    params->disposition = disposition.value_or(params->disposition);
    // Match TabModelJniBridge.openNewTab's mapping for popups. Synchronous
    // Navigate can only create tabs, so open new windows as foreground tabs.
    if (params->disposition == WindowOpenDisposition::kNewPopup) {
      params->disposition = WindowOpenDisposition::kNewBackgroundTab;
    } else if (params->disposition == WindowOpenDisposition::kNewWindow) {
      params->disposition = WindowOpenDisposition::kNewForegroundTab;
    }
    ::Navigate(params);
    return {params->navigated_or_inserted_contents, params->disposition};
#else
    return ChromePopupNavigationDelegate::NavigateWithGesture(features,
                                                              disposition);
#endif  // BUILDFLAG(IS_ANDROID)
  }

 private:
  const content::WeakDocumentPtr opener_;
};

}  // namespace

struct AdBlockPopupThrottleDelegate::Retry {
  BlockedWindowParams window;
  scoped_refptr<network::ResourceRequestBody> post_data;
  std::string extra_headers;
};

AdBlockPopupThrottleDelegate::AdBlockPopupThrottleDelegate() = default;

AdBlockPopupThrottleDelegate::~AdBlockPopupThrottleDelegate() = default;

void AdBlockPopupThrottleDelegate::PrepareRetry(
    const AdBlockPopupOpener& opener,
    content::NavigationHandle& handle) {
  // A later self-navigation belongs to a different document. Don't expose
  // embedded credentials in the blocked-popup UI.
  auto* popup = handle.GetWebContents();
  const auto& url = handle.GetURL();
  if (!popup->GetController().IsInitialBlankNavigation() ||
      !url.SchemeIsHTTPOrHTTPS() || url.has_username() || url.has_password()) {
    return;
  }

  // Retrying from the opener would misattribute another frame's request.
  auto* frame = ActiveOpener(opener.document);
  const auto& initiator = handle.GetInitiatorFrameToken();
  if (!frame || !initiator ||
      content::GlobalRenderFrameHostToken(handle.GetInitiatorProcessId(),
                                          *initiator) !=
          frame->GetGlobalFrameToken()) {
    return;
  }

  scoped_refptr<network::ResourceRequestBody> post_data;
  std::string extra_headers;
  if (handle.IsPost()) {
    // A redirected form may already have been processed by the first server.
    if (!handle.IsFormSubmission() || handle.GetRedirectChain().size() != 1u) {
      return;
    }
    // Keep sensitive data out of the opener's list of pending retries.
    post_data = handle.GetPostData();
    if (!post_data || post_data->contains_sensitive_info()) {
      return;
    }
    // A retry must not need access to files or upload streams.
    if (std::ranges::any_of(*post_data->elements(), [](const auto& element) {
          return element.type() != network::DataElement::Tag::kBytes;
        })) {
      return;
    }
    // Preserve the form encoding, including any multipart boundary, only
    // if it's safe to forward as a header.
    const auto content_type = handle.GetRequestHeaders().GetHeader(
        net::HttpRequestHeaders::kContentType);
    if (!content_type || content_type->empty() ||
        !net::HttpUtil::IsValidHeaderValue(*content_type)) {
      return;
    }
    net::HttpRequestHeaders headers;
    headers.SetHeader(net::HttpRequestHeaders::kContentType, *content_type);
    extra_headers = headers.ToString();
  }

  retry_ = std::make_unique<Retry>(
      BlockedWindowParams(
          url, frame->GetGlobalFrameToken(), opener.origin,
          frame->GetSiteInstance(), content::Referrer(handle.GetReferrer()),
          /*frame_name=*/"", popup->GetOriginalWindowOpenDisposition(),
          blink::mojom::WindowFeatures(), handle.HasUserGesture(),
          !popup->HasOpener()),
      std::move(post_data), std::move(extra_headers));
}

void AdBlockPopupThrottleDelegate::OnPopupBlocked(
    content::WeakDocumentPtr opener,
    const url::Origin& blocked_origin) {
  auto* frame = ActiveOpener(opener);
  if (!frame) {
    return;
  }

  // Android counts each dispatched event, before the observer deduplicates
  // the preference. Report each origin once, independently of the retry list.
  auto retry = std::move(retry_);
  const GURL origin = blocked_origin.GetURL();
  auto* observer = BraveShieldsWebContentsObserver::FromWebContents(
      content::WebContents::FromRenderFrameHost(frame));
  if (!observer || !observer->IsBlockedSubresource(origin.spec())) {
    BraveShieldsWebContentsObserver::DispatchBlockedEvent(
        origin, frame->GetGlobalFrameToken(), kAds);
  }

  frame = ActiveOpener(opener);
  if (!retry || !frame) {
    return;
  }

  auto* web_contents = content::WebContents::FromRenderFrameHost(frame);
  auto* popup_blocker =
      blocked_content::PopupBlockerTabHelper::FromWebContents(web_contents);
  if (!popup_blocker) {
    return;
  }

  auto params =
      retry->window.CreateNavigateParams(frame->GetProcess(), web_contents);
  if (!params.url.SchemeIsHTTPOrHTTPS()) {
    return;
  }
  params.post_data = std::move(retry->post_data);
  params.extra_headers = std::move(retry->extra_headers);
  // The block type is only used for metrics.
  popup_blocker->AddBlockedPopup(std::make_unique<PopupRetryDelegate>(
                                     std::move(params), std::move(opener)),
                                 retry->window.features(),
                                 blocked_content::PopupBlockType::kAbusive);
}

}  // namespace brave_shields
