/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "components/permissions/permission_request_manager.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/check.h"
#include "base/check_is_test.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "components/permissions/permission_request.h"
#include "components/permissions/permission_request_queue.h"
#include "components/permissions/request_type.h"
#include "content/public/browser/web_contents.h"
#include "url/origin.h"

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
#include "brave/components/brave_wallet/browser/permission_utils.h"
#include "brave/components/brave_wallet/common/features.h"
#include "brave/components/permissions/contexts/brave_wallet_permission_request.h"
#endif

namespace permissions {
namespace {

// Like WebContents::HasUncommittedNavigationInPrimaryMainFrame(), except that
// the Google sign-in prompt is never blocked: it is raised for the very
// navigation it defers.
bool HasUncommittedNavigationBlockingPrompt(
    content::WebContents* web_contents,
    const std::vector<std::unique_ptr<PermissionRequest>>& requests,
    const PermissionRequestQueue& pending_requests) {
  if (!web_contents->HasUncommittedNavigationInPrimaryMainFrame()) {
    return false;
  }
  const PermissionRequest* next = nullptr;
  if (!requests.empty()) {
    next = requests.front().get();
  } else if (!pending_requests.IsEmpty()) {
    next = pending_requests.Peek();
  }
  return !next ||
         next->request_type() != RequestType::kBraveGoogleSignInPermission;
}

}  // namespace
}  // namespace permissions

#include <components/permissions/permission_request_manager.cc>

namespace permissions {

bool PermissionRequestManager::ShouldGroupRequests(PermissionRequest* a,
                                                   PermissionRequest* b) const {
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
  if (base::FeatureList::IsEnabled(
          brave_wallet::features::kBraveWalletAccountObjectPermissions)) {
    // Upstream only groups media and exclusive-access requests, so wallet
    // account requests for the same site and coin are grouped here.
    if (a->request_type() == RequestType::kBraveWalletAccount &&
        b->request_type() == RequestType::kBraveWalletAccount &&
        a->requesting_origin() == b->requesting_origin() &&
        static_cast<BraveWalletPermissionRequest*>(a)->coin() ==
            static_cast<BraveWalletPermissionRequest*>(b)->coin()) {
      return true;
    }
  } else {
    // Legacy: each account is a sub-request origin, so group by the site.
    url::Origin origin_a;
    url::Origin origin_b;
    if (a->request_type() == RequestType::kBraveEthereum ||
        a->request_type() == RequestType::kBraveSolana ||
        a->request_type() == RequestType::kBraveCardano ||
        a->request_type() == RequestType::kBravePolkadot) {
      if (a->request_type() == b->request_type() &&
          RequestTypeToContentSettingsType(a->request_type()) &&
          brave_wallet::ParseRequestingOriginFromSubRequest(
              *RequestTypeToContentSettingsType(a->request_type()),
              url::Origin::Create(a->requesting_origin()), &origin_a,
              nullptr) &&
          RequestTypeToContentSettingsType(b->request_type()) &&
          brave_wallet::ParseRequestingOriginFromSubRequest(
              *RequestTypeToContentSettingsType(b->request_type()),
              url::Origin::Create(b->requesting_origin()), &origin_b,
              nullptr) &&
          origin_a == origin_b) {
        return true;
      }
    }
  }
#endif

  return ::permissions::ShouldGroupRequests(a, b);
}

bool PermissionRequestManager::ShouldBeGrouppedInRequests(
    PermissionRequest* a) const {
  DCHECK(!requests_.empty());
  // Called from PermissionRequestManager::GetRequestingOrigin when DCHECK IS ON
  // to adjust the check for grouped requests. |requests_| is cheked by the
  // caller to not be empty.
  if (requests_.front().get() == a) {
    return true;
  }
  return ShouldGroupRequests(requests_.front().get(), a);
}

bool PermissionRequestManager::IsCurrentRequestBraveWalletInitiated() const {
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
  if (!IsRequestInProgress()) {
    return false;
  }
  const RequestType request_type = requests_.front()->request_type();
  return request_type == RequestType::kBraveEthereum ||
         request_type == RequestType::kBraveSolana ||
         request_type == RequestType::kBraveCardano ||
         request_type == RequestType::kBravePolkadot ||
         request_type == RequestType::kBraveWalletAccount;
#else
  return false;
#endif
}

// Accept/Deny/Cancel each sub-request, total size of all passed in requests
// should be equal to current requests_size because we will finalizing all
// current requests in the end. The request callbacks will be called in FIFO
// order.
void PermissionRequestManager::AcceptDenyCancel(
    const std::vector<PermissionRequest*>& accepted_requests,
    const std::vector<PermissionRequest*>& denied_requests,
    const std::vector<PermissionRequest*>& cancelled_requests) {
  if (ignore_callbacks_from_prompt_)
    return;

  DCHECK(view_);
  DCHECK((accepted_requests.size() + denied_requests.size() +
          cancelled_requests.size()) == requests_.size());

  for (const auto& request : requests_) {
    if (std::ranges::contains(accepted_requests, request.get())) {
      PermissionGrantedIncludingDuplicates(request.get(),
                                           /*prompt_options=*/std::monostate(),
                                           /*is_one_time=*/false);
    } else if (std::ranges::contains(denied_requests, request.get())) {
      PermissionDeniedIncludingDuplicates(request.get());
    } else {
      CancelRequestIncludingDuplicates(request.get());
    }
  }

  // Finalize permission with granted if some sub-requests are accepted. If
  // no requests are accepted, finalize with denied if some sub-requests are
  // denied. Otherwise, finalize with dismissed.
  // TODO(jocelyn): This does not have any bad impact atm if we finalize all
  // requests with GRANTED option in the situation that some sub-requests are
  // not granted, but we need to take a deeper look to see how we can finalize
  // requests with different actions.
  PermissionAction action = PermissionAction::DISMISSED;
  if (!accepted_requests.empty()) {
    action = PermissionAction::GRANTED;
  } else if (!denied_requests.empty()) {
    action = PermissionAction::DENIED;
  }
  CurrentRequestsDecided(action, /*prompt_options=*/std::monostate());
}

void PermissionRequestManager::OnTabActiveStateChanged(bool active) {
  tab_is_activated_ = active;

  // OnVisibilityChanged() has logic for |tab_is_active_| state changes.
  // Tab activation state could affect |tab_is_active_| state.
  OnVisibilityChanged(web_contents()->GetVisibility());
}

void PermissionRequestManager::UpdateTabIsHiddenWithTabActivationState() {
  if (!tab_is_activated_.has_value()) {
    return;
  }

  // In split view, permission manager can have invalid tab hidden state.
  // If it's inactive split tab, permission manager should set false
  // to |tab_is_active_| to prevent launching permission bubble from
  // that inactive split tab. Otherwise, it launches permission bubble even
  // it's inactive tab.
  if (tab_is_active_ && !tab_is_activated_.value()) {
    tab_is_active_ = false;
  }
}

}  // namespace permissions
