/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "components/permissions/permission_context_base.h"

#include <algorithm>

#include "base/check.h"
#include "base/time/time.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/permissions/permission_lifetime_manager.h"
#include "components/content_settings/core/browser/content_settings_utils.h"
#include "components/permissions/permission_decision.h"
#include "components/permissions/permission_prompt_decision.h"

#include <components/permissions/permission_context_base.cc>

namespace permissions {

PermissionContextBase::PermissionContextBase(
    content::BrowserContext* browser_context,
    ContentSettingsType content_settings_type,
    network::mojom::PermissionsPolicyFeature permissions_policy_feature)
    : PermissionContextBase_ChromiumImpl(browser_context,
                                         content_settings_type,
                                         permissions_policy_feature) {}

PermissionContextBase::~PermissionContextBase() = default;

void PermissionContextBase::SetPermissionLifetimeManagerFactory(
    const base::RepeatingCallback<
        PermissionLifetimeManager*(content::BrowserContext*)>& factory) {
  permission_lifetime_manager_factory_ = factory;
}

void PermissionContextBase::PermissionDecided(
    const permissions::PermissionPromptDecision& decision,
    const PermissionRequestData& request_data) {
  PermissionLifetimeManager* permission_lifetime_manager =
      permission_lifetime_manager_factory_
          ? permission_lifetime_manager_factory_.Run(browser_context_)
          : nullptr;
  PermissionRequest* permission_request = nullptr;
  if (const auto request_it =
          pending_requests_.find(request_data.id.ToString());
      request_it != pending_requests_.end()) {
    permission_request = &*(request_it->second.first);
  }

  permissions::PermissionPromptDecision brave_decision = decision;
  // Brave doesn't support Chromium's temporary grants (see
  // GetTypesWithTemporaryGrants()), but the embedded permission prompts still
  // offer "Allow this time". Grant the permission until the page is closed
  // instead, like Brave's lifetime option with the same meaning.
  if (decision.overall_decision == PermissionDecision::kAllowThisTime &&
      request_data.IsEmbeddedPermissionElementInitiated() &&
      !std::ranges::contains(content_settings::GetTypesWithTemporaryGrants(),
                             content_settings_type())) {
    // The grant has to be stored: otherwise the embedded prompt is shown again
    // for the already decided request. Without permission lifetimes every
    // grant is permanent, so it is granted like "Allow".
    brave_decision.overall_decision = PermissionDecision::kAllow;
    if (permission_lifetime_manager && permission_request &&
        permission_request->SupportsLifetime()) {
      permission_request->SetLifetime(base::TimeDelta());
    }
  }

  if (permission_lifetime_manager && permission_request) {
    permission_lifetime_manager->PermissionDecided(
        *permission_request, request_data.requesting_origin,
        request_data.embedding_origin, brave_decision.overall_decision);
  }

  PermissionContextBase_ChromiumImpl::PermissionDecided(brave_decision,
                                                        request_data);
}

}  // namespace permissions
