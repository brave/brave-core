// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ui/android/brave_rewards/rewards_page_helper.h"

#include "base/android/jni_android.h"
#include "base/android/jni_string.h"
#include "chrome/android/chrome_jni_headers/BraveRewardsNativeWorker_jni.h"
#include "content/public/browser/web_contents.h"

namespace brave_rewards {

void OpenURLForRewardsPage(content::WebContents& web_contents,
                           const std::string& url) {
  Java_BraveRewardsNativeWorker_openURL(
      base::android::AttachCurrentThread(), web_contents.GetJavaWebContents(),
      base::android::ConvertUTF8ToJavaString(
          base::android::AttachCurrentThread(), url));
}

}  // namespace brave_rewards
