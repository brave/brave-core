/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/android/extensions/brave_extensions_settings_bridge.h"

#include <algorithm>

#include "base/android/callback_android.h"
#include "base/android/jni_android.h"
#include "base/functional/bind.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/profiles/profile.h"
#include "extensions/browser/disable_reason.h"
#include "extensions/browser/extension_prefs.h"
#include "extensions/browser/extension_registrar.h"
#include "extensions/browser/extension_system.h"
#include "extensions/browser/image_loader.h"
#include "extensions/browser/management_policy.h"
#include "extensions/browser/pref_names.h"
#include "extensions/browser/ui_util.h"
#include "extensions/common/extension.h"
#include "extensions/common/extension_resource.h"
#include "extensions/common/extension_set.h"
#include "extensions/common/icons/extension_icon_set.h"
#include "extensions/common/manifest_handlers/icons_handler.h"
#include "third_party/jni_zero/jni_zero.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/gfx/android/java_bitmap.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/image/image.h"

// Must come after all headers that specialize FromJniType() / ToJniType().
#include "brave/browser/ui/android/extensions/jni_headers/BraveExtensionsSettingsBridge_jni.h"

using base::android::JavaRef;
using base::android::ScopedJavaGlobalRef;
using base::android::ScopedJavaLocalRef;

namespace extensions {

namespace {

void OnIconLoaded(ScopedJavaGlobalRef<jobject> callback,
                  const gfx::Image& image) {
  ScopedJavaLocalRef<jobject> java_bitmap;
  const SkBitmap bitmap = image.AsBitmap();
  if (!bitmap.drawsNothing()) {
    java_bitmap =
        gfx::ConvertToJavaBitmap(bitmap, gfx::OomBehavior::kReturnNullOnOom);
  }
  base::android::RunObjectCallbackAndroid(callback, java_bitmap);
}

}  // namespace

BraveExtensionsSettingsBridge::BraveExtensionsSettingsBridge(
    const JavaRef<jobject>& java_object,
    Profile* profile)
    : java_object_(java_object), profile_(profile) {
  registry_observation_.Observe(ExtensionRegistry::Get(profile_));
  // Pinning is a pref, so a pin from another screen updates the list too.
  pref_change_registrar_.Init(profile_->GetPrefs());
  pref_change_registrar_.Add(
      pref_names::kPinnedExtensions,
      base::BindRepeating(&BraveExtensionsSettingsBridge::PostChanged,
                          base::Unretained(this)));
}

BraveExtensionsSettingsBridge::~BraveExtensionsSettingsBridge() = default;

std::vector<ScopedJavaLocalRef<jobject>>
BraveExtensionsSettingsBridge::GetExtensions(JNIEnv* env) {
  std::vector<ScopedJavaLocalRef<jobject>> java_extensions;
  if (!registry_observation_.IsObserving()) {
    return java_extensions;
  }
  ExtensionRegistry* registry = ExtensionRegistry::Get(profile_);
  const ExtensionSet extensions = registry->GenerateInstalledExtensionsSet(
      ExtensionRegistry::ENABLED | ExtensionRegistry::DISABLED |
      ExtensionRegistry::TERMINATED);
  const ExtensionIdList pinned =
      ExtensionPrefs::Get(profile_)->GetPinnedExtensions();
  for (const auto& extension : extensions) {
    if (!ui_util::ShouldDisplayInExtensionSettings(*extension)) {
      continue;
    }
    // A terminated extension crashed but is still on.
    const bool enabled =
        !registry->disabled_extensions().Contains(extension->id());
    java_extensions.push_back(Java_ExtensionInfo_Constructor(
        env, extension->id(), extension->name(), enabled,
        CanToggle(*extension, enabled),
        std::ranges::contains(pinned, extension->id())));
  }
  return java_extensions;
}

void BraveExtensionsSettingsBridge::LoadIcon(JNIEnv* env,
                                             const ExtensionId& extension_id,
                                             int32_t size_px,
                                             const JavaRef<jobject>& callback) {
  const Extension* extension =
      registry_observation_.IsObserving()
          ? ExtensionRegistry::Get(profile_)->GetInstalledExtension(
                extension_id)
          : nullptr;
  ExtensionResource icon =
      extension ? IconsInfo::GetIconResource(extension, size_px,
                                             ExtensionIconSet::Match::kBigger)
                : ExtensionResource();
  if (icon.empty()) {
    base::android::RunObjectCallbackAndroid(callback,
                                            ScopedJavaLocalRef<jobject>());
    return;
  }
  ImageLoader::Get(profile_)->LoadImageAsync(
      extension, icon, gfx::Size(size_px, size_px),
      base::BindOnce(&OnIconLoaded, ScopedJavaGlobalRef<jobject>(callback)));
}

bool BraveExtensionsSettingsBridge::SetEnabled(JNIEnv* env,
                                               const ExtensionId& extension_id,
                                               bool enabled) {
  if (!registry_observation_.IsObserving()) {
    return false;
  }
  ExtensionRegistry* registry = ExtensionRegistry::Get(profile_);
  const bool is_disabled =
      registry->disabled_extensions().Contains(extension_id);
  const Extension* extension = registry->GetExtensionById(
      extension_id, ExtensionRegistry::ENABLED | ExtensionRegistry::DISABLED |
                        ExtensionRegistry::TERMINATED);
  if (!extension) {
    return false;
  }
  if (enabled == !is_disabled) {
    return true;
  }
  if (!CanToggle(*extension, !is_disabled)) {
    return false;
  }

  ExtensionRegistrar* registrar = ExtensionRegistrar::Get(profile_);
  if (enabled) {
    registrar->EnableExtension(extension_id);
  } else {
    registrar->DisableExtension(extension_id,
                                {disable_reason::DISABLE_USER_ACTION});
  }
  return true;
}

void BraveExtensionsSettingsBridge::OnExtensionLoaded(
    content::BrowserContext* browser_context,
    const Extension* extension) {
  PostChanged();
}

void BraveExtensionsSettingsBridge::OnExtensionUnloaded(
    content::BrowserContext* browser_context,
    const Extension* extension,
    UnloadedExtensionReason reason) {
  PostChanged();
}

void BraveExtensionsSettingsBridge::OnExtensionInstalled(
    content::BrowserContext* browser_context,
    const Extension* extension,
    bool is_update) {
  PostChanged();
}

void BraveExtensionsSettingsBridge::OnExtensionUninstalled(
    content::BrowserContext* browser_context,
    const Extension* extension,
    UninstallReason reason) {
  PostChanged();
}

void BraveExtensionsSettingsBridge::OnShutdown(ExtensionRegistry* registry) {
  registry_observation_.Reset();
  pref_change_registrar_.RemoveAll();
}

bool BraveExtensionsSettingsBridge::CanToggle(const Extension& extension,
                                              bool enabled) const {
  const ManagementPolicy* policy =
      ExtensionSystem::Get(profile_)->management_policy();
  if (!policy->UserMayModifySettings(&extension, nullptr)) {
    return false;
  }
  if (enabled) {
    return !policy->MustRemainEnabled(&extension, nullptr);
  }
  // Other disable reasons, e.g. a permissions increase, need a prompt.
  return ExtensionPrefs::Get(profile_)->HasOnlyDisableReason(
             extension.id(), disable_reason::DISABLE_USER_ACTION) &&
         !policy->MustRemainDisabled(&extension, nullptr);
}

void BraveExtensionsSettingsBridge::PostChanged() {
  if (change_pending_) {
    return;
  }
  change_pending_ = true;
  // The registry may be mid-update while observers run.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&BraveExtensionsSettingsBridge::NotifyChanged,
                                weak_factory_.GetWeakPtr()));
}

void BraveExtensionsSettingsBridge::NotifyChanged() {
  change_pending_ = false;
  Java_BraveExtensionsSettingsBridge_onExtensionsChanged(
      base::android::AttachCurrentThread(), java_object_);
}

static jni_zero::JniUniquePtr<BraveExtensionsSettingsBridge>
JNI_BraveExtensionsSettingsBridge_Init(JNIEnv* env,
                                       const JavaRef<jobject>& java_object,
                                       Profile* profile) {
  return jni_zero::MakeUnique<BraveExtensionsSettingsBridge>(java_object,
                                                             profile);
}

}  // namespace extensions

DEFINE_JNI(BraveExtensionsSettingsBridge)
