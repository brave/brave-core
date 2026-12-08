/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/extensions/android/brave_extension_management.h"

// Must come after all headers that specialize FromJniType() / ToJniType().
#include "brave/browser/ui/android/extensions/jni_headers/BraveAndroidExtensions_jni.h"

namespace extensions {

static jboolean JNI_BraveAndroidExtensions_AreAllowed(JNIEnv* env) {
  return AreAndroidExtensionsAllowed();
}

}  // namespace extensions

DEFINE_JNI(BraveAndroidExtensions)
