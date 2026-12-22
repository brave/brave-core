/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_ANDROID_EXTENSIONS_EXTENSIONS_SETTINGS_BRIDGE_H_
#define BRAVE_BROWSER_UI_ANDROID_EXTENSIONS_EXTENSIONS_SETTINGS_BRIDGE_H_

#include <cstdint>
#include <memory>
#include <vector>

#include "base/android/callback_android.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "chrome/browser/extensions/extension_uninstall_dialog.h"
#include "components/prefs/pref_change_registrar.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/browser/extension_registry_observer.h"
#include "extensions/common/extension_id.h"
#include "third_party/jni_zero/jni_zero.h"
#include "ui/gfx/android/java_bitmap.h"

class Profile;

namespace ui {
class WindowAndroid;
}  // namespace ui

namespace extensions {

// The native counterpart of ExtensionsSettingsBridge.java. Lists the
// installed extensions for Settings > Extensions and changes their settings.
class ExtensionsSettingsBridge : public ExtensionRegistryObserver,
                                 public ExtensionUninstallDialog::Delegate {
 public:
  ExtensionsSettingsBridge(const jni_zero::JavaRef<jobject>& java_object,
                           Profile* profile);
  ExtensionsSettingsBridge(const ExtensionsSettingsBridge&) = delete;
  ExtensionsSettingsBridge& operator=(const ExtensionsSettingsBridge&) = delete;
  ~ExtensionsSettingsBridge() override;

  // Returns the extensions shown in settings, or none once the registry has
  // shut down.
  std::vector<jni_zero::ScopedJavaLocalRef<jobject>> GetExtensions(JNIEnv* env);
  // Always runs `callback`, possibly synchronously. The bitmap is null if the
  // extension is unknown, has no icon, or the conversion runs out of memory.
  void LoadIcon(JNIEnv* env,
                const ExtensionId& extension_id,
                int32_t size_px,
                const jni_zero::JavaRef<JCallback<JBitmap>>& callback);
  // Returns true if the extension is now in the requested state. Returns false
  // if the registry has shut down, the extension is unknown, or policy or a
  // non-user disable reason blocks the toggle.
  bool SetEnabled(JNIEnv* env, const ExtensionId& extension_id, bool enabled);
  // Returns true if the extension is now in the requested state. Returns false
  // if the registry has shut down, the extension has no action, or policy
  // force-pins it.
  bool SetPinned(JNIEnv* env, const ExtensionId& extension_id, bool pinned);
  // Returns true if the extension is now in the requested state. Returns false
  // if the registry has shut down, the extension is unknown or can't run in
  // Private tabs, or policy blocks the change.
  bool SetIncognitoEnabled(JNIEnv* env,
                           const ExtensionId& extension_id,
                           bool enabled);
  // Shows the site settings of the extension's own pages.
  void ShowSiteSettings(JNIEnv* env, const ExtensionId& extension_id);
  // Asks to confirm, then uninstalls. Does nothing if the registry has shut
  // down, the extension is unknown, or policy keeps it.
  void Uninstall(JNIEnv* env,
                 const ExtensionId& extension_id,
                 ui::WindowAndroid* window);

  // ExtensionRegistryObserver:
  void OnExtensionLoaded(content::BrowserContext* browser_context,
                         const Extension* extension) override;
  void OnExtensionUnloaded(content::BrowserContext* browser_context,
                           const Extension* extension,
                           UnloadedExtensionReason reason) override;
  void OnExtensionInstalled(content::BrowserContext* browser_context,
                            const Extension* extension,
                            bool is_update) override;
  void OnExtensionUninstalled(content::BrowserContext* browser_context,
                              const Extension* extension,
                              UninstallReason reason) override;
  void OnShutdown(ExtensionRegistry* registry) override;

 private:
  // Whether the user can flip the extension's switch from settings.
  bool CanToggle(const Extension& extension, bool enabled) const;
  bool CanPin(const ExtensionId& extension_id) const;
  bool CanChangeIncognito(const Extension& extension) const;
  bool CanUninstall(const Extension& extension) const;
  // Null if the registry has shut down or the extension is unknown.
  const Extension* GetInstalledExtension(const ExtensionId& extension_id) const;

  // Coalesces registry changes, which can come in bursts.
  void PostChanged();
  void NotifyChanged();

  jni_zero::ScopedJavaGlobalRef<jobject> java_object_;
  bool change_pending_ = false;
  base::ScopedObservation<ExtensionRegistry, ExtensionRegistryObserver>
      registry_observation_{this};
  PrefChangeRegistrar pref_change_registrar_;
  std::unique_ptr<ExtensionUninstallDialog> uninstall_dialog_;
  raw_ptr<Profile> profile_;
  base::WeakPtrFactory<ExtensionsSettingsBridge> weak_factory_{this};
};

}  // namespace extensions

#endif  // BRAVE_BROWSER_UI_ANDROID_EXTENSIONS_EXTENSIONS_SETTINGS_BRIDGE_H_
