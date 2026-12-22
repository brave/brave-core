/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_ANDROID_BRAVE_SHIELDS_CONTENT_SETTINGS_H_
#define BRAVE_BROWSER_ANDROID_BRAVE_SHIELDS_CONTENT_SETTINGS_H_

#include <jni.h>

#include <string>

#include "third_party/jni_zero/jni_zero.h"

namespace chrome {
namespace android {

class BraveShieldsContentSettings {
 public:
  BraveShieldsContentSettings(JNIEnv* env,
                              const jni_zero::JavaRef<jobject>& obj);
  ~BraveShieldsContentSettings();

  void Destroy(JNIEnv* env);
  void DispatchBlockedEventToJava(int tab_id,
                                  const std::string& block_type,
                                  const std::string& subresource);
  void DispatchSavedBandwidthToJava(uint64_t savings);

  static void DispatchSavedBandwidth(uint64_t savings);

  static void DispatchBlockedEvent(int tab_id,
                                   const std::string& block_type,
                                   const std::string& subresource);

 private:
  jni_zero::ScopedJavaGlobalRef<jobject> jobj_;
};

}  // namespace android
}  // namespace chrome

#endif  // BRAVE_BROWSER_ANDROID_BRAVE_SHIELDS_CONTENT_SETTINGS_H_
