/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "chrome/browser/permissions/permission_manager_factory.h"

#include "base/feature_list.h"
#include "base/functional/bind.h"
#include "brave/browser/permissions/permission_lifetime_manager_factory.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/permissions/contexts/brave_google_sign_in_permission_context.h"
#include "brave/components/permissions/contexts/brave_open_ai_chat_permission_context.h"
#include "brave/components/permissions/permission_lifetime_manager.h"
#include "chrome/browser/profiles/profile.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "components/permissions/features.h"
#include "components/permissions/permission_manager.h"

#if BUILDFLAG(ENABLE_BRAVE_WALLET)
#include "brave/components/permissions/contexts/brave_wallet_permission_context.h"
#endif

namespace {

void AddBravePermissionContexts(
    Profile* profile,
    permissions::PermissionManager::PermissionContextMap& permission_contexts) {
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
  permission_contexts[ContentSettingsType::BRAVE_ETHEREUM] =
      std::make_unique<permissions::BraveWalletPermissionContext>(
          profile, ContentSettingsType::BRAVE_ETHEREUM);
  permission_contexts[ContentSettingsType::BRAVE_SOLANA] =
      std::make_unique<permissions::BraveWalletPermissionContext>(
          profile, ContentSettingsType::BRAVE_SOLANA);
  permission_contexts[ContentSettingsType::BRAVE_CARDANO] =
      std::make_unique<permissions::BraveWalletPermissionContext>(
          profile, ContentSettingsType::BRAVE_CARDANO);
  permission_contexts[ContentSettingsType::BRAVE_POLKADOT] =
      std::make_unique<permissions::BraveWalletPermissionContext>(
          profile, ContentSettingsType::BRAVE_POLKADOT);
#endif
  permission_contexts[ContentSettingsType::BRAVE_GOOGLE_SIGN_IN] =
      std::make_unique<permissions::BraveGoogleSignInPermissionContext>(
          profile);
  permission_contexts[ContentSettingsType::BRAVE_OPEN_AI_CHAT] =
      std::make_unique<permissions::BraveOpenAIChatPermissionContext>(profile);

  if (base::FeatureList::IsEnabled(
          permissions::features::kPermissionLifetime)) {
    auto factory =
        base::BindRepeating(&PermissionLifetimeManagerFactory::GetForProfile);
    for (auto& permission_context : permission_contexts) {
      permission_context.second->SetPermissionLifetimeManagerFactory(factory);
    }
  }
}

}  // namespace

#include <chrome/browser/permissions/permission_manager_factory.cc>
