/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "components/permissions/permission_util.h"

#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/containers/buildflags/buildflags.h"
#include "components/permissions/permission_uma_util.h"
#include "content/public/browser/render_process_host.h"
#include "content/public/browser/storage_partition.h"
#include "third_party/blink/public/common/permissions/permission_utils.h"

#if BUILDFLAG(ENABLE_CONTAINERS)
#include "brave/components/containers/content/browser/storage_partition_utils.h"
#include "brave/components/containers/core/common/features.h"
#endif

#define PermissionUtil PermissionUtil_ChromiumImpl

#include <components/permissions/permission_util.cc>
#undef PermissionUtil

namespace permissions {

// static
std::string PermissionUtil::GetPermissionString(
    ContentSettingsType content_type) {
  switch (content_type) {
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
    case ContentSettingsType::BRAVE_ETHEREUM:
      return "BraveEthereum";
    case ContentSettingsType::BRAVE_SOLANA:
      return "BraveSolana";
    case ContentSettingsType::BRAVE_CARDANO:
      return "BraveCardano";
    case ContentSettingsType::BRAVE_POLKADOT:
      return "BravePolkadot";
#endif
    case ContentSettingsType::BRAVE_GOOGLE_SIGN_IN:
      return "BraveGoogleSignInPermission";
    case ContentSettingsType::BRAVE_OPEN_AI_CHAT:
      return "BraveOpenAIChatPermission";
    default:
      return PermissionUtil_ChromiumImpl::GetPermissionString(content_type);
  }
}

// static
bool PermissionUtil::GetPermissionType(ContentSettingsType type,
                                       blink::PermissionType* out) {
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
  if (type == ContentSettingsType::BRAVE_ETHEREUM ||
      type == ContentSettingsType::BRAVE_SOLANA ||
      type == ContentSettingsType::BRAVE_CARDANO ||
      type == ContentSettingsType::BRAVE_POLKADOT) {
    *out = PermissionType::WINDOW_MANAGEMENT;
    return true;
  }
#endif
  if (type == ContentSettingsType::BRAVE_GOOGLE_SIGN_IN) {
    *out = PermissionType::BRAVE_GOOGLE_SIGN_IN;
    return true;
  }
  if (type == ContentSettingsType::BRAVE_OPEN_AI_CHAT) {
    *out = PermissionType::BRAVE_OPEN_AI_CHAT;
    return true;
  }

  return PermissionUtil_ChromiumImpl::GetPermissionType(type, out);
}

// static
bool PermissionUtil::IsPermission(ContentSettingsType type) {
  switch (type) {
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
    case ContentSettingsType::BRAVE_ETHEREUM:
    case ContentSettingsType::BRAVE_SOLANA:
    case ContentSettingsType::BRAVE_CARDANO:
    case ContentSettingsType::BRAVE_POLKADOT:
      return true;
#endif
    case ContentSettingsType::BRAVE_GOOGLE_SIGN_IN:
    case ContentSettingsType::BRAVE_OPEN_AI_CHAT:
      return true;
    default:
      return PermissionUtil_ChromiumImpl::IsPermission(type);
  }
}

PermissionType PermissionUtil::ContentSettingsTypeToPermissionType(
    ContentSettingsType permission) {
  switch (permission) {
    case ContentSettingsType::BRAVE_ADS:
      return PermissionType::BRAVE_ADS;
    case ContentSettingsType::BRAVE_TRACKERS:
      return PermissionType::BRAVE_TRACKERS;
    case ContentSettingsType::BRAVE_HTTP_UPGRADABLE_RESOURCES:
      return PermissionType::BRAVE_HTTP_UPGRADABLE_RESOURCES;
    case ContentSettingsType::BRAVE_FINGERPRINTING_V2:
      return PermissionType::BRAVE_FINGERPRINTING_V2;
    case ContentSettingsType::BRAVE_SHIELDS:
      return PermissionType::BRAVE_SHIELDS;
    case ContentSettingsType::BRAVE_REFERRERS:
      return PermissionType::BRAVE_REFERRERS;
    case ContentSettingsType::BRAVE_COOKIES:
      return PermissionType::BRAVE_COOKIES;
    case ContentSettingsType::BRAVE_SPEEDREADER:
      return PermissionType::BRAVE_SPEEDREADER;
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
    case ContentSettingsType::BRAVE_ETHEREUM:
      return PermissionType::BRAVE_ETHEREUM;
    case ContentSettingsType::BRAVE_SOLANA:
      return PermissionType::BRAVE_SOLANA;
    case ContentSettingsType::BRAVE_CARDANO:
      return PermissionType::BRAVE_CARDANO;
    case ContentSettingsType::BRAVE_POLKADOT:
      return PermissionType::BRAVE_POLKADOT;
#endif
    case ContentSettingsType::BRAVE_GOOGLE_SIGN_IN:
      return PermissionType::BRAVE_GOOGLE_SIGN_IN;
    case ContentSettingsType::BRAVE_OPEN_AI_CHAT:
      return PermissionType::BRAVE_OPEN_AI_CHAT;
    default:
      return PermissionUtil_ChromiumImpl::ContentSettingsTypeToPermissionType(
          permission);
  }
}

GURL PermissionUtil::GetCanonicalOrigin(ContentSettingsType permission,
                                        const GURL& requesting_origin,
                                        const GURL& embedding_origin) {
#if BUILDFLAG(ENABLE_BRAVE_WALLET)
  // Wallet permissions are keyed on the requesting site, not the embedder.
  if (permission == ContentSettingsType::BRAVE_ETHEREUM ||
      permission == ContentSettingsType::BRAVE_SOLANA ||
      permission == ContentSettingsType::BRAVE_CARDANO ||
      permission == ContentSettingsType::BRAVE_POLKADOT) {
    return requesting_origin;
  }
#endif

  return PermissionUtil_ChromiumImpl::GetCanonicalOrigin(
      permission, requesting_origin, embedding_origin);
}

// static
bool PermissionUtil::IsPermissionBlockedInPartition(
    ContentSettingsType permission,
    const GURL& requesting_origin,
    content::RenderProcessHost* render_process_host) {
#if BUILDFLAG(ENABLE_CONTAINERS)
  if (base::FeatureList::IsEnabled(containers::features::kContainers)) {
    const auto& config =
        render_process_host->GetStoragePartition()->GetConfig();
    if (containers::IsContainersStoragePartition(config)) {
      return false;
    }
  }
#endif
  return PermissionUtil_ChromiumImpl::IsPermissionBlockedInPartition(
      permission, requesting_origin, render_process_host);
}

}  // namespace permissions
