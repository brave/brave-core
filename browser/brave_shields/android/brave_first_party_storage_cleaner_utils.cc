/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <cstddef>

#include "base/android/jni_android.h"
#include "base/android/jni_string.h"
#include "brave/browser/brave_shields/android/jni_headers/BraveFirstPartyStorageCleanerUtils_jni.h"
#include "brave/browser/ephemeral_storage/ephemeral_storage_service_factory.h"
#include "brave/browser/ephemeral_storage/ephemeral_storage_tab_helper.h"
#include "brave/components/ephemeral_storage/ephemeral_storage_service.h"
#include "chrome/browser/android/tab_android.h"
#include "chrome/browser/profiles/profile.h"
#include "content/public/browser/security_principal.h"
#include "content/public/browser/site_instance.h"
#include "content/public/browser/web_contents.h"
#include "net/base/url_util.h"
#include "url/gurl.h"

namespace brave_shields {

static void JNI_BraveFirstPartyStorageCleanerUtils_CleanupTLDFirstPartyStorage(
    JNIEnv* env,
    const jni_zero::JavaRef<jobject>& tab_object) {
  CHECK(env);
  // Validate that GetNativeTab returned a valid TabAndroid pointer
  // GetNativeTab handles null JavaRef validation internally
  TabAndroid* tab_android = TabAndroid::GetNativeTab(env, tab_object);
  if (!tab_android) {
    return;
  }

  content::WebContents* web_contents = tab_android->web_contents();
  if (!web_contents) {
    return;
  }

  auto* site_instance = web_contents->GetSiteInstance();
  CHECK(site_instance);

  auto* ephemeral_storage_service =
      EphemeralStorageServiceFactory::GetForContext(
          web_contents->GetBrowserContext());
  if (!ephemeral_storage_service) {
    return;
  }

  // Start manual cleanup.
  ephemeral_storage_service->CleanupTLDFirstPartyStorage(
      web_contents->GetLastCommittedURL(),
      site_instance->GetSecurityPrincipal().GetStoragePartitionConfig(), true);
}

static void
JNI_BraveFirstPartyStorageCleanerUtils_TriggerCurrentAppStateNotification(
    JNIEnv* env,
    const base::android::JavaRef<jobject>& j_profile) {
  CHECK(env);
  Profile* profile = Profile::FromJavaObject(j_profile);
  if (!profile) {
    return;
  }

  auto* ephemeral_storage_service =
      EphemeralStorageServiceFactory::GetForContext(
          static_cast<content::BrowserContext*>(profile));
  if (!ephemeral_storage_service) {
    return;
  }

  ephemeral_storage_service->TriggerCurrentAppStateNotification();
}

static jboolean JNI_BraveFirstPartyStorageCleanerUtils_IsScheduledForCleanup(
    JNIEnv* env,
    const base::android::JavaRef<jobject>& j_profile,
    const base::android::JavaRef<jstring>& j_url) {
  CHECK(env);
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

}  // namespace brave_shields

DEFINE_JNI(BraveFirstPartyStorageCleanerUtils)
