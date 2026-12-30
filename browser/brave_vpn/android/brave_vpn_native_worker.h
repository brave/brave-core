/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_BRAVE_VPN_ANDROID_BRAVE_VPN_NATIVE_WORKER_H_
#define BRAVE_BROWSER_BRAVE_VPN_ANDROID_BRAVE_VPN_NATIVE_WORKER_H_

#include <jni.h>

#include <string>

#include "base/memory/weak_ptr.h"
#include "third_party/jni_zero/jni_zero.h"

namespace chrome {
namespace android {
class BraveVpnNativeWorker {
 public:
  BraveVpnNativeWorker(JNIEnv* env, const jni_zero::JavaRef<jobject>& obj);
  ~BraveVpnNativeWorker();

  BraveVpnNativeWorker(const BraveVpnNativeWorker&) = delete;
  BraveVpnNativeWorker& operator=(const BraveVpnNativeWorker&) = delete;

  void Destroy(JNIEnv* env, const jni_zero::JavaRef<jobject>& jcaller);

  void GetTimezonesForRegions(JNIEnv* env);

  void OnGetTimezonesForRegions(const std::string& timezones_json,
                                bool success);

  void GetHostnamesForRegion(
      JNIEnv* env,
      const jni_zero::JavaRef<jstring>& region,
      const jni_zero::JavaRef<jstring>& region_precision);

  void OnGetHostnamesForRegion(const std::string& hostname_json, bool success);

  void GetWireguardProfileCredentials(
      JNIEnv* env,
      const jni_zero::JavaRef<jstring>& subscriber_credential,
      const jni_zero::JavaRef<jstring>& public_key,
      const jni_zero::JavaRef<jstring>& hostname);

  void OnGetWireguardProfileCredentials(
      const std::string& wireguard_profile_credentials_json,
      bool success);

  void VerifyCredentials(
      JNIEnv* env,
      const jni_zero::JavaRef<jstring>& hostname,
      const jni_zero::JavaRef<jstring>& client_id,
      const jni_zero::JavaRef<jstring>& subscriber_credential,
      const jni_zero::JavaRef<jstring>& api_auth_token);

  void OnVerifyCredentials(const std::string& verify_credentials_json,
                           bool success);
  void InvalidateCredentials(
      JNIEnv* env,
      const jni_zero::JavaRef<jstring>& hostname,
      const jni_zero::JavaRef<jstring>& client_id,
      const jni_zero::JavaRef<jstring>& subscriber_credential,
      const jni_zero::JavaRef<jstring>& api_auth_token);

  void OnInvalidateCredentials(const std::string& invalidate_credentials_json,
                               bool success);

  void GetSubscriberCredential(
      JNIEnv* env,
      const jni_zero::JavaRef<jstring>& product_type,
      const jni_zero::JavaRef<jstring>& product_id,
      const jni_zero::JavaRef<jstring>& validation_method,
      const jni_zero::JavaRef<jstring>& purchase_token,
      const jni_zero::JavaRef<jstring>& bundle_id);

  void GetSubscriberCredentialV12(JNIEnv* env);

  void OnGetSubscriberCredential(const std::string& subscriber_credential,
                                 bool success);

  void VerifyPurchaseToken(JNIEnv* env,
                           const jni_zero::JavaRef<jstring>& purchase_token,
                           const jni_zero::JavaRef<jstring>& product_id,
                           const jni_zero::JavaRef<jstring>& product_type,
                           const jni_zero::JavaRef<jstring>& bundle_id);

  void OnVerifyPurchaseToken(const std::string& purchase_token,
                             const std::string& product_id,
                             const std::string& json_response,
                             bool success);

  void ReloadPurchasedState(JNIEnv* env);

  jboolean IsPurchasedUser(JNIEnv* env);

  bool IsSupportedRegion(JNIEnv* env);

  void ReportForegroundP3A(JNIEnv* env);
  void ReportBackgroundP3A(JNIEnv* env,
                           jlong session_start_time_ms,
                           jlong session_end_time_ms);

 private:
  jni_zero::ScopedJavaGlobalWeakRef<> weak_java_brave_vpn_native_worker_;
  base::WeakPtrFactory<BraveVpnNativeWorker> weak_factory_;
};
}  // namespace android
}  // namespace chrome

#endif  // BRAVE_BROWSER_BRAVE_VPN_ANDROID_BRAVE_VPN_NATIVE_WORKER_H_
