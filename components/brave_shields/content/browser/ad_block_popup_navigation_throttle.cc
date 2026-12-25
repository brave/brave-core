// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/brave_shields/content/browser/ad_block_popup_navigation_throttle.h"

#include <memory>
#include <string>
#include <utility>

#include "base/check.h"
#include "base/functional/bind.h"
#include "base/task/single_thread_task_runner.h"
#include "base/time/time.h"
#include "brave/components/brave_shields/content/browser/shields_settings_origin.h"
#include "brave/components/brave_shields/core/browser/ad_block_engine_wrapper.h"
#include "brave/components/brave_shields/core/browser/ad_block_request_type.h"
#include "brave/components/brave_shields/core/browser/ad_block_service.h"
#include "brave/components/brave_shields/core/browser/brave_shields_settings_service.h"
#include "brave/components/brave_shields/core/common/shields_settings.mojom.h"
#include "components/blocked_content/popup_blocker.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/weak_document_ptr.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace brave_shields {

namespace {

// Keep expired state until a primary page change so another OnWindowOpened
// cannot register the same initial blank window again.
class PopupState : public content::WebContentsObserver,
                   public content::WebContentsUserData<PopupState> {
 public:
  ~PopupState() override = default;

  bool IsCandidate() const {
    return base::TimeTicks::Now() - last_commit_ <=
           AdBlockPopupNavigationThrottle::kCandidateLifetime;
  }

  // Only the original document can receive UI. Matching survives its loss.
  const content::WeakDocumentPtr opener_document;
  const url::Origin opener_origin;
  // The opener's URL for Shields settings lookups. Empty means the profile
  // defaults apply.
  const GURL settings_url;

 private:
  friend WebContentsUserData;

  PopupState(content::WebContents* web_contents,
             content::WeakDocumentPtr document,
             const url::Origin& origin,
             const GURL& url)
      : content::WebContentsObserver(web_contents),
        content::WebContentsUserData<PopupState>(*web_contents),
        opener_document(std::move(document)),
        opener_origin(origin),
        settings_url(url) {}

  // History updates and subframe commits must not extend the lifetime.
  void PrimaryPageChanged(content::Page&) override {
    // A slow navigation can outlive the deadline, and page activations can
    // skip throttle registration entirely. Neither should revive a candidate.
    if (!IsCandidate()) {
      web_contents()->RemoveUserData(UserDataKey());  // Deletes this.
      return;
    }
    last_commit_ = base::TimeTicks::Now();
  }

  // The initial empty document may never commit a navigation.
  base::TimeTicks last_commit_ = base::TimeTicks::Now();

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(PopupState);

bool ShouldBlockOnTaskRunner(const GURL& url,
                             const url::Origin& source,
                             const std::string& method,
                             bool aggressive,
                             AdBlockEngineWrapper* engine_wrapper) {
  auto result = engine_wrapper->ShouldStartRequest(
      url, AdBlockRequestType::kPopup, source, method, aggressive, false, false,
      false);
  return result.important || (result.matched && !result.has_exception);
}

}  // namespace

// static
void AdBlockPopupNavigationThrottle::MaybeCreateAndAdd(
    content::NavigationThrottleRegistry& registry,
    AdBlockService* ad_block_service,
    BraveShieldsSettingsService* settings_service,
    std::unique_ptr<Delegate> delegate) {
  if (!ad_block_service || !settings_service) {
    return;
  }

  content::NavigationHandle& handle = registry.GetNavigationHandle();

  if (!handle.IsInPrimaryMainFrame() || !handle.IsRendererInitiated()) {
    return;
  }

  const PopupState* state =
      PopupState::FromWebContents(handle.GetWebContents());
  if (!state || !state->IsCandidate()) {
    return;
  }

  if (!settings_service->IsBraveShieldsEnabled(state->settings_url)) {
    return;
  }

  const mojom::AdBlockMode ad_block_mode =
      settings_service->GetAdBlockMode(state->settings_url);

  if (ad_block_mode == mojom::AdBlockMode::ALLOW) {
    return;
  }

  registry.AddThrottle(std::make_unique<AdBlockPopupNavigationThrottle>(
      registry, ad_block_service, settings_service,
      AdBlockPopupOpener{
          .document = state->opener_document,
          .origin = state->opener_origin,
          .aggressive = ad_block_mode == mojom::AdBlockMode::AGGRESSIVE,
      },
      std::move(delegate)));
}

// static
void AdBlockPopupNavigationThrottle::OnWindowOpened(
    content::WebContents* new_contents,
    content::RenderFrameHost* opener,
    const HostContentSettingsMap& settings_map) {
  // Only a window that a page opens has an original disposition, while a tab
  // opened via middle-click or cmd-click doesn't.
  if (!blocked_content::ConsiderForPopupBlocking(
          new_contents->GetOriginalWindowOpenDisposition())) {
    return;
  }

  // This can also be called for a window that is already open, since OpenURL
  // fires DidOpenRequestedURL too. Its opener doesn't change, and it stays
  // expired if it has expired.
  if (!new_contents->GetController().IsInitialBlankNavigation()) {
    return;
  }

  // Match Chromium's popup permission check, including "Always allow" from
  // the blocked-popup UI. Filter rules still use the frame that opened it.
  const GURL& url = opener->GetOutermostMainFrame()->GetLastCommittedURL();
  const ContentSetting permission =
      url.is_valid()
          ? settings_map.GetContentSetting(url, url,
                                           ContentSettingsType::POPUPS)
          : settings_map.GetDefaultContentSetting(ContentSettingsType::POPUPS);
  if (permission == CONTENT_SETTING_ALLOW) {
    return;
  }

  PopupState::CreateForWebContents(
      new_contents, opener->GetWeakDocumentPtr(),
      opener->GetLastCommittedOrigin(),
      ShieldsSettingsOrigin::ForFrame(*opener).GetURL());
}

AdBlockPopupNavigationThrottle::AdBlockPopupNavigationThrottle(
    content::NavigationThrottleRegistry& registry,
    AdBlockService* ad_block_service,
    BraveShieldsSettingsService* settings_service,
    AdBlockPopupOpener opener,
    std::unique_ptr<Delegate> delegate)
    : content::NavigationThrottle(registry),
      opener_(std::move(opener)),
      delegate_(std::move(delegate)),
      ad_block_service_(ad_block_service),
      settings_service_(settings_service) {
  CHECK(delegate_);
}

AdBlockPopupNavigationThrottle::~AdBlockPopupNavigationThrottle() = default;

content::NavigationThrottle::ThrottleCheckResult
AdBlockPopupNavigationThrottle::WillStartRequest() {
  // A later redirect may be blocked. Save the original GET before the URL
  // and referrer change.
  if (navigation_handle()->GetRequestMethod() == "GET") {
    delegate_->PrepareRetry(opener_, *navigation_handle());
  }
  return CheckRequest();
}

content::NavigationThrottle::ThrottleCheckResult
AdBlockPopupNavigationThrottle::WillRedirectRequest() {
  return CheckRequest();
}

content::NavigationThrottle::ThrottleCheckResult
AdBlockPopupNavigationThrottle::CheckRequest() {
  content::NavigationHandle* handle = navigation_handle();
  const GURL& url = handle->GetURL();

  if (!url.SchemeIsHTTPOrHTTPS()) {
    return PROCEED;
  }

  // The opener determines the ad-blocking mode. Shields down at the
  // destination exempts only this hop, so redirects are still checked.
  if (!settings_service_->IsBraveShieldsEnabled(url)) {
    return PROCEED;
  }

  // GetRequestMethod() keeps the initial method across redirects.
  std::string method = handle->GetRequestMethod();
  if (method == "POST" && !handle->IsPost()) {
    method = "GET";
  }

  ad_block_service_->AsyncCallAndReplyWithResult<bool>(
      base::BindOnce(&ShouldBlockOnTaskRunner, url, opener_.origin,
                     std::move(method), opener_.aggressive),
      base::BindOnce(&AdBlockPopupNavigationThrottle::OnShouldBlock,
                     weak_ptr_factory_.GetWeakPtr()));
  return DEFER;
}

void AdBlockPopupNavigationThrottle::OnShouldBlock(bool should_block) {
  if (!should_block) {
    Resume();
    return;
  }

  auto& handle = *navigation_handle();
  // Only the initial block guarantees the form has not been submitted.
  if (handle.IsPost() && !handle.WasServerRedirect()) {
    delegate_->PrepareRetry(opener_, handle);
  }
  auto weak_this = weak_ptr_factory_.GetWeakPtr();
  delegate_->OnPopupBlocked(opener_.document,
                            url::Origin::Create(handle.GetURL()));
  if (!weak_this) {
    return;
  }

  // Closing the window destroys this throttle, so it's posted.
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(&content::WebContents::Close,
                     navigation_handle()->GetWebContents()->GetWeakPtr()));
  // Deletes `this`.
  CancelDeferredNavigation(CANCEL_AND_IGNORE);
}

const char* AdBlockPopupNavigationThrottle::GetNameForLogging() {
  return "AdBlockPopupNavigationThrottle";
}

}  // namespace brave_shields
