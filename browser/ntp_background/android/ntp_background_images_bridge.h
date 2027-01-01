/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_NTP_BACKGROUND_ANDROID_NTP_BACKGROUND_IMAGES_BRIDGE_H_
#define BRAVE_BROWSER_NTP_BACKGROUND_ANDROID_NTP_BACKGROUND_IMAGES_BRIDGE_H_

#include <memory>
#include <optional>

#include "base/android/jni_android.h"
#include "base/compiler_specific.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "brave/components/ntp_background_images/browser/ntp_background_images_service.h"
#include "brave/components/ntp_background_images/buildflags/buildflags.h"
#include "components/keyed_service/content/browser_context_keyed_service_factory.h"
#include "components/keyed_service/core/keyed_service.h"

class Profile;

#if BUILDFLAG(ENABLE_CUSTOM_BACKGROUND)
class CustomBackgroundFileManager;
#endif  // BUILDFLAG(ENABLE_CUSTOM_BACKGROUND)

namespace base {
template <typename T>
class NoDestructor;
class DictValue;
class FilePath;
}  // namespace base

namespace ntp_background_images {
struct NTPBackgroundImagesData;
struct NTPSponsoredContentData;
class ViewCounterService;
}  // namespace ntp_background_images

class NTPBackgroundImagesBridge
    : public ntp_background_images::NTPBackgroundImagesService::Observer,
      public KeyedService {
 public:
  explicit NTPBackgroundImagesBridge(Profile* profile);
  NTPBackgroundImagesBridge(const NTPBackgroundImagesBridge&) = delete;
  NTPBackgroundImagesBridge& operator=(const NTPBackgroundImagesBridge&) =
      delete;
  ~NTPBackgroundImagesBridge() override;

  void WallpaperLogoClicked(
      JNIEnv* env,
      const base::android::JavaRef<jobject>& obj,
      const base::android::JavaRef<jstring>& jwallpaperId,
      const base::android::JavaRef<jstring>& jcreativeInstanceId,
      const base::android::JavaRef<jstring>& jdestinationUrl,
      int metricType);
  void GetCurrentWallpaper(JNIEnv* env,
                           const base::android::JavaRef<jobject>& obj,
                           const base::android::JavaRef<jobject>& callback,
                           bool allow_sponsored_content);

#if BUILDFLAG(ENABLE_CUSTOM_BACKGROUND)
  // Background customization (Brave backgrounds / custom image / solid
  // color), used by the "Customize background images" settings screens.
  int32_t GetSelectedBackgroundType(JNIEnv* env,
                                    const base::android::JavaRef<jobject>& obj);
  base::android::ScopedJavaLocalRef<jstring> GetSelectedColor(
      JNIEnv* env,
      const base::android::JavaRef<jobject>& obj);
  bool ShouldUseRandomColor(JNIEnv* env,
                            const base::android::JavaRef<jobject>& obj);
  void SelectBraveBackground(JNIEnv* env,
                             const base::android::JavaRef<jobject>& obj);
  void SelectColorBackground(JNIEnv* env,
                             const base::android::JavaRef<jobject>& obj,
                             const base::android::JavaRef<jstring>& jcolor,
                             bool random);
  void SaveAndSelectCustomImage(
      JNIEnv* env,
      const base::android::JavaRef<jobject>& obj,
      const base::android::JavaRef<jstring>& jsource_file_path,
      const base::android::JavaRef<jobject>& callback);
#endif  // BUILDFLAG(ENABLE_CUSTOM_BACKGROUND)

  base::android::ScopedJavaLocalRef<jobject> GetJavaObject();

 private:
  void GetCurrentWallpaperCallback(
      base::android::ScopedJavaGlobalRef<jobject> callback,
      std::optional<base::DictValue> data);
#if BUILDFLAG(ENABLE_CUSTOM_BACKGROUND)
  void OnCustomImageSaved(base::android::ScopedJavaGlobalRef<jobject> callback,
                          const base::FilePath& saved_file_path);
#endif  // BUILDFLAG(ENABLE_CUSTOM_BACKGROUND)
  void OnBackgroundImagesDataDidUpdate(
      ntp_background_images::NTPBackgroundImagesData* data) override;
  void DeprecatedOnSponsoredContentDidUpdate(
      ntp_background_images::NTPSponsoredContentData* data) override;

  base::android::ScopedJavaLocalRef<jobject> CreateWallpaper(
      const base::DictValue& data);
  base::android::ScopedJavaLocalRef<jobject> CreateNewTabTakeoverWallpaper(
      const base::DictValue& data);

  raw_ptr<Profile> profile_ = nullptr;
  raw_ptr<ntp_background_images::ViewCounterService> view_counter_service_ =
      nullptr;
  base::ScopedObservation<
      ntp_background_images::NTPBackgroundImagesService,
      ntp_background_images::NTPBackgroundImagesService::Observer>
      ntp_background_images_service_observation_{this};
  base::android::ScopedJavaGlobalRef<jobject> java_object_;

#if BUILDFLAG(ENABLE_CUSTOM_BACKGROUND)
  // Owned here, rather than constructed per-call, so its WeakPtrFactory stays
  // alive across the async save pipeline SaveAndSelectCustomImage() kicks
  // off - a per-call temporary would be destroyed before any of that work's
  // ThreadPool continuations run, silently dropping the whole operation.
  std::unique_ptr<CustomBackgroundFileManager> custom_background_file_manager_;
#endif  // BUILDFLAG(ENABLE_CUSTOM_BACKGROUND)

  base::WeakPtrFactory<NTPBackgroundImagesBridge> weak_ptr_factory_{this};
};

namespace ntp_background_images {

class NTPBackgroundImagesBridgeFactory
    : public BrowserContextKeyedServiceFactory {
 public:
  NTPBackgroundImagesBridgeFactory(const NTPBackgroundImagesBridgeFactory&) =
      delete;
  NTPBackgroundImagesBridgeFactory& operator=(
      const NTPBackgroundImagesBridgeFactory&) = delete;

  static NTPBackgroundImagesBridgeFactory* GetInstance();
  static NTPBackgroundImagesBridge* GetForProfile(Profile* profile);

 private:
  friend base::NoDestructor<NTPBackgroundImagesBridgeFactory>;

  NTPBackgroundImagesBridgeFactory();
  ~NTPBackgroundImagesBridgeFactory() override;

  // BrowserContextKeyedServiceFactory:
  std::unique_ptr<KeyedService> BuildServiceInstanceForBrowserContext(
      content::BrowserContext* context) const override;
  bool ServiceIsCreatedWithBrowserContext() const override;
};

}  // namespace ntp_background_images

#endif  // BRAVE_BROWSER_NTP_BACKGROUND_ANDROID_NTP_BACKGROUND_IMAGES_BRIDGE_H_
