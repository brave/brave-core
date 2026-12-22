/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "chrome/android/chrome_jni_headers/BraveLocalState_jni.h"
#include "chrome/browser/browser_process.h"
#include "components/prefs/pref_service.h"
#include "third_party/jni_zero/jni_zero.h"

namespace chrome {
namespace android {

static jni_zero::ScopedJavaLocalRef<jobject> JNI_BraveLocalState_GetPrefService(
    JNIEnv* env) {
  return g_browser_process->local_state()->GetJavaObject();
}

static void JNI_BraveLocalState_CommitPendingWrite(JNIEnv* env) {
  g_browser_process->local_state()->CommitPendingWrite();
}

}  // namespace android
}  // namespace chrome

DEFINE_JNI(BraveLocalState)
