// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/brave_shields/content/browser/ad_block_popup_navigation_throttle.h"

#include <memory>
#include <string>
#include <utility>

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

// How long after its last commit a window's navigations are still checked.
// Same as uBO.
constexpr base::TimeDelta kCandidateLifetime = base::Seconds(10);

// Kept for a window a page opened, for as long as the window is a candidate.
class PopupState : public content::WebContentsObserver,
                   public content::WebContentsUserData<PopupState> {
 public:
  ~PopupState() override = default;

  bool IsCandidate() const {
    return base::TimeTicks::Now() - last_commit_ <= kCandidateLifetime;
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

  if (!handle.IsInPrimaryMainFrame()) {
    return;
  }

  content::WebContents* popup = handle.GetWebContents();
  const PopupState* state = PopupState::FromWebContents(popup);

  if (!state) {
    return;
  }

  // Like uBO, a window that stops being a candidate never is one again.
  if (!state->IsCandidate()) {
    popup->RemoveUserData(PopupState::UserDataKey());
    return;
  }

  // After the expiry check, so a navigation the user starts can still expire
  // the window.
  if (!handle.IsRendererInitiated()) {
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
    content::RenderFrameHost* opener) {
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
      settings_service_(settings_service) {}

AdBlockPopupNavigationThrottle::~AdBlockPopupNavigationThrottle() = default;

content::NavigationThrottle::ThrottleCheckResult
AdBlockPopupNavigationThrottle::WillStartRequest() {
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
