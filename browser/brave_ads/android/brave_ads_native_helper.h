/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_BRAVE_ADS_ANDROID_BRAVE_ADS_NATIVE_HELPER_H_
#define BRAVE_BROWSER_BRAVE_ADS_ANDROID_BRAVE_ADS_NATIVE_HELPER_H_

#include "chrome/browser/profiles/android/profile_jni/Profile_shared_jni.h"
#include "third_party/jni_zero/jni_zero.h"

namespace brave_ads {

static jboolean JNI_BraveAdsNativeHelper_IsSupportedRegion(
    JNIEnv* env,
    const jni_zero::JavaRef<JProfile>& j_profile_android);

static void JNI_BraveAdsNativeHelper_ClearData(
    JNIEnv* env,
    const jni_zero::JavaRef<JProfile>& j_profile_android);

static void JNI_BraveAdsNativeHelper_OnNotificationAdShown(
    JNIEnv* env,
    const jni_zero::JavaRef<JProfile>& j_profile_android,
    const jni_zero::JavaRef<jstring>& j_notification_id);

static void JNI_BraveAdsNativeHelper_OnNotificationAdClosed(
    JNIEnv* env,
    const jni_zero::JavaRef<JProfile>& j_profile_android,
    const jni_zero::JavaRef<jstring>& j_notification_id,
    jboolean j_by_user);

static void JNI_BraveAdsNativeHelper_OnNotificationAdClicked(
    JNIEnv* env,
    const jni_zero::JavaRef<JProfile>& j_profile_android,
    const jni_zero::JavaRef<jstring>& j_notification_id);

}  // namespace brave_ads

#endif  // BRAVE_BROWSER_BRAVE_ADS_ANDROID_BRAVE_ADS_NATIVE_HELPER_H_
