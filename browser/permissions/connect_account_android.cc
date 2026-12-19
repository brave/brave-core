/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "base/android/jni_android.h"
#include "base/android/jni_string.h"
#include "brave/browser/brave_wallet/brave_wallet_service_factory.h"
#include "brave/components/brave_wallet/browser/brave_wallet_service.h"
#include "brave/components/brave_wallet/browser/keyring_service.h"
#include "brave/components/brave_wallet/browser/permission_utils.h"
#include "brave/components/brave_wallet/common/common_utils.h"
#include "brave/components/permissions/contexts/brave_wallet_permission_context.h"
#include "chrome/android/chrome_jni_headers/ConnectAccountFragment_jni.h"
#include "components/permissions/permission_util.h"
#include "components/permissions/request_type.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"

static bool JNI_ConnectAccountFragment_ConnectAccount(
    JNIEnv* env,
    const base::android::JavaRef<jstring>& java_account_unique_key,
    const base::android::JavaRef<jobject>& java_web_contents) {
  content::WebContents* web_contents =
      content::WebContents::FromJavaWebContents(java_web_contents);

  if (web_contents == nullptr) {
    return false;
  }

  content::BrowserContext* browser_context = web_contents->GetBrowserContext();

  auto* wallet_service =
      brave_wallet::BraveWalletServiceFactory::GetServiceForContext(
          browser_context);
  if (!wallet_service) {
    return false;
  }

  // Resolve against the wallet's own accounts, so only an account that exists
  // can be granted.
  auto account_info = wallet_service->keyring_service()->FindAccountByUniqueKey(
      base::android::ConvertJavaStringToUTF8(env, java_account_unique_key));
  if (!account_info) {
    return false;
  }
  const auto& account_id = account_info->account_id;

  // ConnectAccountFragment names the primary main frame's origin, and so do its
  // connected accounts list and Disconnect. Grant to that same frame: using the
  // focused frame would let a cross-origin subframe holding focus receive a
  // durable permission the user was never shown and cannot revoke from that
  // screen.
  content::RenderFrameHost* rfh = web_contents->GetPrimaryMainFrame();
  if (!rfh) {
    return false;
  }
  if (!brave_wallet::IsValidDappOrigin(rfh->GetLastCommittedOrigin())) {
    return false;
  }

  auto content_settings_type =
      brave_wallet::CoinTypeToContentSettingsType(account_id->coin);

  if (!content_settings_type) {
    return false;
  }

  if (permissions::BraveWalletPermissionContext::HasRequestsInProgress(
          rfh, permissions::ContentSettingsTypeToRequestType(
                   *content_settings_type))) {
    return false;
  }

  const blink::PermissionType permission =
      permissions::PermissionUtil::ContentSettingsTypeToPermissionType(
          *content_settings_type);
  const url::Origin& origin = rfh->GetLastCommittedOrigin();

  // Tapping Connect in the panel is the consent, so the grant is written here
  // directly. IsPermissionDenied must run before AddPermission: on a blocked
  // site HasPermission returns false, which would make AddPermission write an
  // allow rule over the block.
  if (permissions::BraveWalletPermissionContext::IsPermissionDenied(
          permission, browser_context, origin) ||
      !permissions::BraveWalletPermissionContext::AddPermission(
          browser_context, origin, account_id)) {
    return false;
  }

  return true;
}

DEFINE_JNI(ConnectAccountFragment)
