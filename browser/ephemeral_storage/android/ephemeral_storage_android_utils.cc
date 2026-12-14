/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "base/android/jni_android.h"
#include "base/android/jni_string.h"
#include "brave/browser/ephemeral_storage/android/jni_headers/EphemeralStorageAndroidUtils_jni.h"
#include "brave/browser/ephemeral_storage/ephemeral_storage_service_factory.h"
#include "brave/components/ephemeral_storage/ephemeral_storage_service.h"
#include "chrome/browser/profiles/profile.h"
#include "net/base/url_util.h"
#include "url/gurl.h"

namespace ephemeral_storage {

static jboolean JNI_EphemeralStorageAndroidUtils_IsScheduledForCleanup(
    JNIEnv* env,
    const base::android::JavaRef<jobject>& j_profile,
    const base::android::JavaRef<jstring>& j_url) {
  Profile* profile = Profile::FromJavaObject(j_profile);
  if (!profile) {
    return false;
  }

  auto* ephemeral_storage_service =
      EphemeralStorageServiceFactory::GetForContext(profile);
  if (!ephemeral_storage_service) {
    return false;
  }

  const GURL url(base::android::ConvertJavaStringToUTF8(env, j_url));
  return ephemeral_storage_service->IsScheduledForCleanup(
      net::URLToEphemeralStorageDomain(url));
}

}  // namespace ephemeral_storage

DEFINE_JNI(EphemeralStorageAndroidUtils)
