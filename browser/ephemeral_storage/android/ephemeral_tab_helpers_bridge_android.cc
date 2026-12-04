/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "base/android/jni_android.h"
#include "base/check.h"
#include "brave/browser/brave_tab_helpers.h"
#include "content/public/browser/web_contents.h"

#include "brave/browser/ephemeral_storage/android/jni_headers/EphemeralTabHelpersBridge_jni.h"

namespace ephemeral_storage {

static void JNI_EphemeralTabHelpersBridge_AttachPrivacySensitiveTabHelpers(
    JNIEnv* env,
    const base::android::JavaRef<jobject>& java_web_contents) {
  content::WebContents* web_contents =
      content::WebContents::FromJavaWebContents(java_web_contents);
  CHECK(web_contents);
  brave::AttachPrivacySensitiveTabHelpers(web_contents);
}

}  // namespace ephemeral_storage

DEFINE_JNI(EphemeralTabHelpersBridge)
