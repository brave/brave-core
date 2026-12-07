/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "base/android/jni_android.h"
#include "base/android/jni_string.h"
#include "base/check.h"
#include "brave/components/brave_wallet/browser/permission_utils.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom-shared.h"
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
    const base::android::JavaRef<jstring>& java_account_address,
    jint account_id_coin,
    const base::android::JavaRef<jobject>& java_web_contents) {
  content::WebContents* web_contents =
      content::WebContents::FromJavaWebContents(java_web_contents);

  if (web_contents == nullptr) {
    return false;
  }

  std::string account_address =
      base::android::ConvertJavaStringToUTF8(java_account_address);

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

  brave_wallet::mojom::CoinType coin =
      static_cast<brave_wallet::mojom::CoinType>(account_id_coin);
  CHECK(brave_wallet::mojom::IsKnownEnumValue(coin));

  auto content_settings_type =
      brave_wallet::CoinTypeToContentSettingsType(coin);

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
  content::BrowserContext* browser_context = web_contents->GetBrowserContext();
  const url::Origin& origin = rfh->GetLastCommittedOrigin();

  // Tapping Connect in the panel is the consent, so the grant is written here
  // directly. IsPermissionDenied must run before AddPermission: on a blocked
  // site HasPermission succeeds with has_permission == false, which would make
  // AddPermission write an allow rule over the block.
  if (permissions::BraveWalletPermissionContext::IsPermissionDenied(
          permission, browser_context, origin) ||
      !permissions::BraveWalletPermissionContext::AddPermission(
          permission, browser_context, origin, account_address)) {
    return false;
  }

  return true;
}

DEFINE_JNI(ConnectAccountFragment)
