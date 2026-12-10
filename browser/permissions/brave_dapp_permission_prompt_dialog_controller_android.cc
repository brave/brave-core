/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */
#include "brave/browser/permissions/brave_dapp_permission_prompt_dialog_controller_android.h"

#include <string>
#include <utility>
#include <vector>

#include "base/android/jni_android.h"
#include "base/android/jni_array.h"
#include "base/android/jni_string.h"
#include "brave/browser/brave_wallet/brave_wallet_service_factory.h"
#include "brave/components/brave_wallet/browser/brave_wallet_service.h"
#include "brave/components/brave_wallet/browser/brave_wallet_utils.h"
#include "brave/components/brave_wallet/browser/keyring_service.h"
#include "chrome/android/chrome_jni_headers/BraveDappPermissionPromptDialog_jni.h"
#include "content/public/browser/web_contents.h"
#include "third_party/blink/public/mojom/favicon/favicon_url.mojom.h"
#include "ui/android/view_android.h"
#include "ui/android/window_android.h"
#include "url/gurl.h"

namespace {

GURL GetFavIconURL(const std::vector<blink::mojom::FaviconURLPtr>& candidates) {
  for (const auto& candidate : candidates) {
    if (!candidate->icon_url.is_valid() ||
        candidate->icon_type != blink::mojom::FaviconIconType::kFavicon)
      continue;

    return candidate->icon_url;
  }

  return GURL();
}

}  // namespace

BraveDappPermissionPromptDialogController::
    BraveDappPermissionPromptDialogController(
        Delegate* delegate,
        content::WebContents* web_contents,
        brave_wallet::mojom::CoinType coin_type,
        const url::Origin& requesting_origin)
    : delegate_(delegate),
      web_contents_(web_contents),
      coin_type_(coin_type),
      requesting_origin_(requesting_origin) {}

BraveDappPermissionPromptDialogController::
    ~BraveDappPermissionPromptDialogController() {
  DismissDialog();
}

void BraveDappPermissionPromptDialogController::ShowDialog() {
  if (!GetOrCreateJavaObject())
    return;

  JNIEnv* env = base::android::AttachCurrentThread();
  Java_BraveDappPermissionPromptDialog_show(env, GetOrCreateJavaObject());
}

void BraveDappPermissionPromptDialogController::OnPrimaryButtonClicked(
    JNIEnv* env,
    const base::android::JavaRef<jobjectArray>& account_unique_keys,
    int permission_lifetime_option) {
  std::vector<std::string> unique_keys;
  base::android::AppendJavaStringArrayToStringVector(env, account_unique_keys,
                                                     &unique_keys);

  auto* wallet_service =
      brave_wallet::BraveWalletServiceFactory::GetServiceForContext(
          web_contents_->GetBrowserContext());
  if (!wallet_service) {
    return;
  }

  // Resolve against the wallet's own accounts, so only accounts that exist can
  // be granted.
  std::vector<brave_wallet::mojom::AccountIdPtr> allowed_accounts;
  for (const auto& unique_key : unique_keys) {
    auto account_info =
        wallet_service->keyring_service()->FindAccountByUniqueKey(unique_key);
    if (!account_info) {
      return;
    }
    allowed_accounts.push_back(std::move(account_info->account_id));
  }
  delegate_->ConnectToSite(std::move(allowed_accounts),
                           permission_lifetime_option);
}

void BraveDappPermissionPromptDialogController::OnNegativeButtonClicked(
    JNIEnv* env) {
  delegate_->CancelConnectToSite();
}

void BraveDappPermissionPromptDialogController::OnDialogDismissed(JNIEnv* env) {
  java_object_.Reset();
  delegate_->OnDialogDismissed();
}

void BraveDappPermissionPromptDialogController::DismissDialog() {
  if (java_object_) {
    Java_BraveDappPermissionPromptDialog_dismissDialog(
        base::android::AttachCurrentThread(), java_object_);
  }
}

base::android::ScopedJavaGlobalRef<jobject>
BraveDappPermissionPromptDialogController::GetOrCreateJavaObject() {
  if (java_object_)
    return java_object_;

  if (web_contents_->GetNativeView() == nullptr ||
      web_contents_->GetNativeView()->GetWindowAndroid() == nullptr)
    return nullptr;  // No window attached (yet or anymore).

  GURL fav_icon_url = GetFavIconURL(web_contents_->GetFaviconURLs());
  JNIEnv* env = base::android::AttachCurrentThread();
  ui::ViewAndroid* view_android = web_contents_->GetNativeView();
  // Pass the origin that receives the grant, so the dialog always shows the
  // site the user is actually granting access to.
  auto origin_info = brave_wallet::MakeOriginInfo(requesting_origin_);
  return java_object_ = Java_BraveDappPermissionPromptDialog_create(
             env, reinterpret_cast<intptr_t>(this),
             view_android->GetWindowAndroid()->GetJavaObject(),
             base::android::ConvertUTF8ToJavaString(
                 env, fav_icon_url.is_valid() ? fav_icon_url.spec() : ""),
             static_cast<int32_t>(coin_type_),
             base::android::ConvertUTF8ToJavaString(env,
                                                    origin_info->origin_spec),
             base::android::ConvertUTF8ToJavaString(
                 env, origin_info->e_tld_plus_one));
}

DEFINE_JNI(BraveDappPermissionPromptDialog)
