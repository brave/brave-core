/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_NTP_BACKGROUND_ANDROID_NTP_BACKGROUND_IMAGES_BRIDGE_H_
#define BRAVE_BROWSER_NTP_BACKGROUND_ANDROID_NTP_BACKGROUND_IMAGES_BRIDGE_H_

#include <memory>
#include <optional>

#include "base/android/callback_android.h"
#include "base/android/jni_android.h"
#include "base/compiler_specific.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "brave/components/ntp_background_images/browser/ntp_background_images_service.h"
#include "chrome/android/chrome_jni_headers/NTPBackgroundImagesBridge_shared_jni.h"
#include "components/keyed_service/content/browser_context_keyed_service_factory.h"
#include "components/keyed_service/core/keyed_service.h"

class Profile;

namespace base {
template <typename T>
class NoDestructor;
class DictValue;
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
      const jni_zero::JavaRef<jobject>& obj,
      const jni_zero::JavaRef<jstring>& jwallpaperId,
      const jni_zero::JavaRef<jstring>& jcreativeInstanceId,
      const jni_zero::JavaRef<jstring>& jdestinationUrl,
      int metricType);
  void GetCurrentWallpaper(
      JNIEnv* env,
      const jni_zero::JavaRef<jobject>& obj,
      const jni_zero::JavaRef<JCallback<JNTPImage>>& callback,
      bool allow_sponsored_content);

  jni_zero::ScopedJavaLocalRef<jobject> GetJavaObject();

 private:
  void GetCurrentWallpaperCallback(
      jni_zero::ScopedJavaGlobalRef<JCallback<JNTPImage>> callback,
      std::optional<base::DictValue> data);
  void OnBackgroundImagesDataDidUpdate(
      ntp_background_images::NTPBackgroundImagesData* data) override;
  void DeprecatedOnSponsoredContentDidUpdate(
      ntp_background_images::NTPSponsoredContentData* data) override;

  jni_zero::ScopedJavaLocalRef<jobject> CreateWallpaper(
      const base::DictValue& data);
  jni_zero::ScopedJavaLocalRef<jobject> CreateNewTabTakeoverWallpaper(
      const base::DictValue& data);

  raw_ptr<Profile> profile_ = nullptr;
  raw_ptr<ntp_background_images::ViewCounterService> view_counter_service_ =
      nullptr;
  base::ScopedObservation<
      ntp_background_images::NTPBackgroundImagesService,
      ntp_background_images::NTPBackgroundImagesService::Observer>
      ntp_background_images_service_observation_{this};
  jni_zero::ScopedJavaGlobalRef<jobject> java_object_;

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
