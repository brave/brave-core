/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "components/permissions/permission_request.h"

#include <optional>
#include <vector>

#include "base/check.h"
#include "base/containers/fixed_flat_set.h"
#include "base/notreached.h"
#include "build/build_config.h"
#include "components/grit/brave_components_strings.h"
#include "components/strings/grit/components_strings.h"
#include "third_party/widevine/cdm/buildflags.h"

#define PermissionRequest PermissionRequest_ChromiumImpl
#define IsDuplicateOf IsDuplicateOf_ChromiumImpl

// `kWidevine` and `kBraveOnDeviceSpeechModel` are handled by an override in
// their own `PermissionRequest` subclass and the Brave Wallet permissions have
// their own permission request prompt.
#if BUILDFLAG(IS_ANDROID)
// CHROMIUM_SRC_INTERNAL_USE
#define BRAVE_ENUM_ITEMS_FOR_SWITCH            \
  case RequestType::kBraveEthereum:            \
  case RequestType::kBraveSolana:              \
  case RequestType::kBraveCardano:             \
  case RequestType::kBravePolkadot:            \
  case RequestType::kBraveWalletAccount:       \
  case RequestType::kWidevine:                 \
  case RequestType::kBraveOnDeviceSpeechModel: \
    NOTREACHED();
#else
// CHROMIUM_SRC_INTERNAL_USE
#define BRAVE_ENUM_ITEMS_FOR_SWITCH            \
  case RequestType::kBraveEthereum:            \
  case RequestType::kBraveSolana:              \
  case RequestType::kBraveCardano:             \
  case RequestType::kBravePolkadot:            \
  case RequestType::kBraveWalletAccount:       \
  case RequestType::kWidevine:                 \
  case RequestType::kBraveOnDeviceSpeechModel: \
    NOTREACHED();
#endif

// For permission strings that we also need on Android, we need to use
// a string that has a placeholder ($1) in it.
// CHROMIUM_SRC_INTERNAL_USE
#define BRAVE_ENUM_ITEMS_FOR_SWITCH_DESKTOP              \
  BRAVE_ENUM_ITEMS_FOR_SWITCH                            \
  case RequestType::kBraveGoogleSignInPermission:        \
    message_id = IDS_GOOGLE_SIGN_IN_PERMISSION_FRAGMENT; \
    break;                                               \
  case RequestType::kBraveOpenAIChat:                    \
    message_id = IDS_OPEN_AI_CHAT_PERMISSION_FRAGMENT;   \
    break;

// CHROMIUM_SRC_INTERNAL_USE
#define BRAVE_ENUM_ITEMS_FOR_SWITCH_ANDROID       \
  BRAVE_ENUM_ITEMS_FOR_SWITCH                     \
  case RequestType::kBraveGoogleSignInPermission: \
    message_id = IDS_GOOGLE_SIGN_IN_INFOBAR_TEXT; \
    break;                                        \
  case RequestType::kBraveOpenAIChat:             \
    message_id = IDS_OPEN_AI_CHAT_INFOBAR_TEXT;   \
    break;

namespace {
#if BUILDFLAG(IS_ANDROID)
const unsigned int IDS_VR_INFOBAR_TEXT_OVERRIDE = IDS_VR_INFOBAR_TEXT;
#else
const unsigned int IDS_VR_PERMISSION_FRAGMENT_OVERRIDE =
    IDS_VR_PERMISSION_FRAGMENT;
#endif
}  // namespace

#if BUILDFLAG(IS_ANDROID)
// For PermissionRequest::GetDialogMessageText
#undef IDS_VR_INFOBAR_TEXT
#define IDS_VR_INFOBAR_TEXT     \
  IDS_VR_INFOBAR_TEXT_OVERRIDE; \
  break;                        \
  BRAVE_ENUM_ITEMS_FOR_SWITCH_ANDROID
#else
// For PermissionRequest::GetMessageTextFragment
#undef IDS_VR_PERMISSION_FRAGMENT
#define IDS_VR_PERMISSION_FRAGMENT     \
  IDS_VR_PERMISSION_FRAGMENT_OVERRIDE; \
  break;                               \
  BRAVE_ENUM_ITEMS_FOR_SWITCH_DESKTOP
#endif

#include <components/permissions/permission_request.cc>
#undef IDS_VR_INFOBAR_TEXT
#undef IDS_VR_PERMISSION_FRAGMENT
#undef BRAVE_ENUM_ITEMS_FOR_SWITCH_ANDROID
#undef BRAVE_ENUM_ITEMS_FOR_SWITCH_DESKTOP
#undef BRAVE_ENUM_ITEMS_FOR_SWITCH
#undef IsDuplicateOf
#undef PermissionRequest

namespace permissions {

PermissionRequest::PermissionRequest(
    std::unique_ptr<PermissionRequestData> request_data,
    PermissionDecidedCallback permission_decided_callback,
    base::OnceClosure request_finished_callback,
    bool uses_automatic_embargo)
    : PermissionRequest_ChromiumImpl(std::move(request_data),
                                     std::move(permission_decided_callback),
                                     std::move(request_finished_callback),
                                     uses_automatic_embargo) {}

PermissionRequest::~PermissionRequest() = default;

#if BUILDFLAG(IS_ANDROID)
PermissionRequest::AnnotatedMessageText
PermissionRequest::GetDialogAnnotatedMessageText(
    const GURL& embedding_origin) const {
  if (request_type() != RequestType::kStorageAccess) {
    return PermissionRequest_ChromiumImpl::GetDialogAnnotatedMessageText(
        embedding_origin);
  }
  std::u16string requesting_origin_string_formatted =
      url_formatter::FormatUrlForSecurityDisplay(
          requesting_origin(),
          url_formatter::SchemeDisplay::OMIT_CRYPTOGRAPHIC);
  std::u16string embedding_origin_string_formatted =
      url_formatter::FormatUrlForSecurityDisplay(
          embedding_origin, url_formatter::SchemeDisplay::OMIT_CRYPTOGRAPHIC);
  return AnnotatedMessageText(
      l10n_util::GetStringFUTF16(IDS_STORAGE_ACCESS_INFOBAR_TEXT,
                                 requesting_origin_string_formatted,
                                 embedding_origin_string_formatted),
      /*bolded_ranges=*/{});
}

// static
PermissionRequest::AnnotatedMessageText
PermissionRequest::GetDialogAnnotatedMessageText(
    std::u16string requesting_origin_formatted_for_display,
    int message_id,
    bool format_origin_bold) {
  return PermissionRequest_ChromiumImpl::GetDialogAnnotatedMessageText(
      requesting_origin_formatted_for_display, message_id, format_origin_bold);
}
#endif

bool PermissionRequest::SupportsLifetime() const {
  static constexpr auto kExcludedTypes = base::MakeFixedFlatSet<RequestType>(
      {RequestType::kDiskQuota, RequestType::kMultipleDownloads,
       RequestType::kBraveOnDeviceSpeechModel,
#if BUILDFLAG(IS_ANDROID)
       RequestType::kProtectedMediaIdentifier,
#else
    RequestType::kRegisterProtocolHandler,
#endif  // BUILDFLAG(IS_ANDROID)
#if BUILDFLAG(ENABLE_WIDEVINE)
       RequestType::kWidevine
#endif  // BUILDFLAG(ENABLE_WIDEVINE)
      });
  return !kExcludedTypes.contains(request_type());
}

void PermissionRequest::SetLifetime(std::optional<base::TimeDelta> lifetime) {
  DCHECK(SupportsLifetime());
  lifetime_ = std::move(lifetime);
}

const std::optional<base::TimeDelta>& PermissionRequest::GetLifetime() const {
  DCHECK(SupportsLifetime());
  return lifetime_;
}

bool PermissionRequest::IsDuplicateOf(PermissionRequest* other_request) const {
  return PermissionRequest_ChromiumImpl::IsDuplicateOf_ChromiumImpl(
      other_request);
}

base::SafeRef<PermissionRequest> PermissionRequest::GetSafeRef() {
  return weak_factory_.GetSafeRef();
}

}  // namespace permissions
