/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <optional>
#include <string>

#include "base/android/jni_string.h"
#include "brave/browser/extensions/android/brave_extension_management.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/notifications/notification_platform_bridge.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/common/constants.h"
#include "extensions/common/extension.h"
#include "url/gurl.h"

// Must come after all headers that specialize FromJniType() / ToJniType().
#include "brave/browser/ui/android/extensions/jni_headers/BraveAndroidExtensions_jni.h"

namespace extensions {

static bool JNI_BraveAndroidExtensions_AreAllowed(JNIEnv* env) {
  return AreAndroidExtensionsAllowed();
}

// Same lookup as desktop's PlatformNotificationServiceImpl::
// DisplayNameForContextMessage(). The registry is shared with incognito.
static std::optional<std::string> JNI_BraveAndroidExtensions_GetExtensionName(
    JNIEnv* env,
    const std::string& origin,
    const std::string& profile_id) {
  GURL url(origin);
  if (!url.SchemeIs(kExtensionScheme)) {
    return std::nullopt;
  }
  ProfileManager* profile_manager = g_browser_process->profile_manager();
  if (!profile_manager) {
    return std::nullopt;
  }
  Profile* profile =
      profile_manager->GetProfileByPath(profile_manager->user_data_dir().Append(
          NotificationPlatformBridge::GetProfileBaseNameFromProfileId(
              profile_id)));
  if (!profile) {
    return std::nullopt;
  }
  const Extension* extension =
      ExtensionRegistry::Get(profile)->GetExtensionById(
          url.GetHost(), ExtensionRegistry::EVERYTHING);
  if (!extension) {
    return std::nullopt;
  }
  return extension->name();
}

}  // namespace extensions

DEFINE_JNI(BraveAndroidExtensions)
