/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/android/extensions/extensions_settings_bridge.h"

#include <algorithm>
#include <optional>

#include "base/android/callback_android.h"
#include "base/android/jni_android.h"
#include "base/android/jni_string.h"
#include "base/functional/bind.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/extensions/extension_util.h"
#include "chrome/browser/prefs/incognito_mode_prefs.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/android/extensions/extension_site_settings_android.h"
#include "chrome/browser/ui/toolbar/toolbar_actions_model.h"
#include "extensions/browser/disable_reason.h"
#include "extensions/browser/extension_prefs.h"
#include "extensions/browser/extension_registrar.h"
#include "extensions/browser/extension_system.h"
#include "extensions/browser/extension_util.h"
#include "extensions/browser/image_loader.h"
#include "extensions/browser/management_policy.h"
#include "extensions/browser/pref_names.h"
#include "extensions/browser/ui_util.h"
#include "extensions/browser/uninstall_reason.h"
#include "extensions/common/extension.h"
#include "extensions/common/extension_resource.h"
#include "extensions/common/extension_set.h"
#include "extensions/common/icons/extension_icon_set.h"
#include "extensions/common/manifest_handlers/icons_handler.h"
#include "extensions/common/manifest_handlers/options_page_info.h"
#include "third_party/jni_zero/jni_zero.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/android/window_android.h"
#include "ui/gfx/android/java_bitmap.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/image/image.h"
#include "url/gurl.h"

// Must come after all headers that specialize FromJniType() / ToJniType().
#include "brave/browser/ui/android/extensions/jni_headers/ExtensionsSettingsBridge_jni.h"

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

ExtensionsSettingsBridge::ExtensionsSettingsBridge(
    const JavaRef<jobject>& java_object,
    Profile* profile)
    : java_object_(java_object), profile_(profile) {
  registry_observation_.Observe(ExtensionRegistry::Get(profile_));
  // Pinning is a pref, so a pin from another screen updates the list too.
  pref_change_registrar_.Init(profile_->GetPrefs());
  pref_change_registrar_.Add(
      pref_names::kPinnedExtensions,
      base::BindRepeating(&ExtensionsSettingsBridge::PostChanged,
                          base::Unretained(this)));
}

ExtensionsSettingsBridge::~ExtensionsSettingsBridge() {
  // Closing the dialog calls back into the delegate.
  uninstall_dialog_.reset();
}

std::vector<ScopedJavaLocalRef<jobject>>
ExtensionsSettingsBridge::GetExtensions(JNIEnv* env) {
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
        std::ranges::contains(pinned, extension->id()), CanPin(extension->id()),
        util::IsIncognitoEnabled(extension->id(), profile_),
        CanChangeIncognito(*extension),
        OptionsPageInfo::HasOptionsPage(extension.get())
            ? std::optional(
                  OptionsPageInfo::GetOptionsPage(extension.get()).spec())
            : std::nullopt,
        CanUninstall(*extension)));
  }
  return java_extensions;
}

void ExtensionsSettingsBridge::LoadIcon(JNIEnv* env,
                                        const ExtensionId& extension_id,
                                        int32_t size_px,
                                        const JavaRef<jobject>& callback) {
  const Extension* extension = GetInstalledExtension(extension_id);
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

bool ExtensionsSettingsBridge::SetEnabled(JNIEnv* env,
                                          const ExtensionId& extension_id,
                                          bool enabled) {
  // The registry has shut down.
  if (!registry_observation_.IsObserving()) {
    return false;
  }
  ExtensionRegistry* registry = ExtensionRegistry::Get(profile_);
  const bool is_disabled =
      registry->disabled_extensions().Contains(extension_id);
  const Extension* extension = registry->GetExtensionById(
      extension_id, ExtensionRegistry::ENABLED | ExtensionRegistry::DISABLED |
                        ExtensionRegistry::TERMINATED);
  // Unknown extension.
  if (!extension) {
    return false;
  }
  // Already in the requested state.
  if (enabled == !is_disabled) {
    return true;
  }
  // Blocked by policy or a non-user disable reason.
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

bool ExtensionsSettingsBridge::SetPinned(JNIEnv* env,
                                         const ExtensionId& extension_id,
                                         bool pinned) {
  // The registry has shut down.
  if (!registry_observation_.IsObserving()) {
    return false;
  }
  // No action, or force-pinned by policy.
  if (!CanPin(extension_id)) {
    return false;
  }
  ToolbarActionsModel* model = ToolbarActionsModel::Get(profile_);
  if (model->IsActionPinned(extension_id) != pinned) {
    // Updates the list through the pinned extensions pref.
    model->SetActionVisibility(extension_id, pinned);
  }
  return true;
}

bool ExtensionsSettingsBridge::SetIncognitoEnabled(
    JNIEnv* env,
    const ExtensionId& extension_id,
    bool enabled) {
  const Extension* extension = GetInstalledExtension(extension_id);
  // The registry has shut down, or unknown extension.
  if (!extension) {
    return false;
  }
  // Already in the requested state.
  if (util::IsIncognitoEnabled(extension_id, profile_) == enabled) {
    return true;
  }
  // Can't run in Private tabs, or blocked by policy.
  if (!CanChangeIncognito(*extension)) {
    return false;
  }
  util::SetIsIncognitoEnabled(extension_id, profile_, enabled);
  // Only an enabled extension is reloaded, so the change isn't always observed.
  PostChanged();
  return true;
}

void ExtensionsSettingsBridge::ShowSiteSettings(
    JNIEnv* env,
    const ExtensionId& extension_id) {
  // Without a tab, it opens in a settings activity.
  ShowExtensionSiteSettings(/*web_contents=*/nullptr, extension_id);
}

void ExtensionsSettingsBridge::Uninstall(JNIEnv* env,
                                         const ExtensionId& extension_id,
                                         ui::WindowAndroid* window) {
  const Extension* extension = GetInstalledExtension(extension_id);
  // The registry has shut down, unknown extension, or blocked by policy.
  if (!extension || !CanUninstall(*extension)) {
    return;
  }
  // The same dialog as chrome://extensions, which also uninstalls. The list
  // updates once it's uninstalled.
  uninstall_dialog_ = ExtensionUninstallDialog::Create(profile_, window, this);
  uninstall_dialog_->ConfirmUninstall(extension,
                                      UNINSTALL_REASON_USER_INITIATED,
                                      UNINSTALL_SOURCE_CHROME_EXTENSIONS_PAGE);
}

void ExtensionsSettingsBridge::OnExtensionLoaded(
    content::BrowserContext* browser_context,
    const Extension* extension) {
  PostChanged();
}

void ExtensionsSettingsBridge::OnExtensionUnloaded(
    content::BrowserContext* browser_context,
    const Extension* extension,
    UnloadedExtensionReason reason) {
  PostChanged();
}

void ExtensionsSettingsBridge::OnExtensionInstalled(
    content::BrowserContext* browser_context,
    const Extension* extension,
    bool is_update) {
  PostChanged();
}

void ExtensionsSettingsBridge::OnExtensionUninstalled(
    content::BrowserContext* browser_context,
    const Extension* extension,
    UninstallReason reason) {
  PostChanged();
}

void ExtensionsSettingsBridge::OnShutdown(ExtensionRegistry* registry) {
  registry_observation_.Reset();
  pref_change_registrar_.RemoveAll();
}

bool ExtensionsSettingsBridge::CanToggle(const Extension& extension,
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

bool ExtensionsSettingsBridge::CanPin(const ExtensionId& extension_id) const {
  // Only enabled extensions with an action are in the model.
  ToolbarActionsModel* model = ToolbarActionsModel::Get(profile_);
  return model && model->actions_initialized() &&
         model->HasAction(extension_id) &&
         !model->IsActionForcePinned(extension_id);
}

bool ExtensionsSettingsBridge::CanChangeIncognito(
    const Extension& extension) const {
  return util::CanBeIncognitoEnabled(&extension) &&
         IncognitoModePrefs::IsIncognitoAllowed(profile_) &&
         ExtensionSystem::Get(profile_)
             ->management_policy()
             ->UserMayModifySettings(&extension, nullptr);
}

bool ExtensionsSettingsBridge::CanUninstall(const Extension& extension) const {
  const ManagementPolicy* policy =
      ExtensionSystem::Get(profile_)->management_policy();
  return policy->UserMayModifySettings(&extension, nullptr) &&
         !policy->MustRemainInstalled(&extension, nullptr);
}

const Extension* ExtensionsSettingsBridge::GetInstalledExtension(
    const ExtensionId& extension_id) const {
  if (!registry_observation_.IsObserving()) {
    return nullptr;
  }
  return ExtensionRegistry::Get(profile_)->GetInstalledExtension(extension_id);
}

void ExtensionsSettingsBridge::PostChanged() {
  if (change_pending_) {
    return;
  }
  change_pending_ = true;
  // The registry may be mid-update while observers run.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&ExtensionsSettingsBridge::NotifyChanged,
                                weak_factory_.GetWeakPtr()));
}

void ExtensionsSettingsBridge::NotifyChanged() {
  change_pending_ = false;
  Java_ExtensionsSettingsBridge_onExtensionsChanged(
      base::android::AttachCurrentThread(), java_object_);
}

static jni_zero::JniUniquePtr<ExtensionsSettingsBridge>
JNI_ExtensionsSettingsBridge_Init(JNIEnv* env,
                                  const JavaRef<jobject>& java_object,
                                  Profile* profile) {
  return jni_zero::MakeUnique<ExtensionsSettingsBridge>(java_object, profile);
}

}  // namespace extensions

DEFINE_JNI(ExtensionsSettingsBridge)
