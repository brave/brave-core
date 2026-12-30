/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "brave/browser/ntp_background/android/ntp_background_images_bridge.h"

#include <stddef.h>
#include <stdint.h>

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/android/callback_android.h"
#include "base/android/jni_array.h"
#include "base/android/jni_string.h"
#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/no_destructor.h"
#include "base/values.h"
#include "brave/browser/brave_browser_process.h"
#include "brave/browser/ntp_background/android/jni_headers/NTPBackgroundImagesBridge_jni.h"
#include "brave/browser/ntp_background/view_counter_service_factory.h"
#include "brave/components/brave_ads/core/mojom/brave_ads.mojom.h"
#include "brave/components/brave_referrals/browser/brave_referrals_service.h"
#include "brave/components/brave_stats/browser/brave_stats_updater_util.h"
#include "brave/components/ntp_background_images/browser/ntp_background_images_data.h"
#include "brave/components/ntp_background_images/browser/sponsored_content/new_tab_takeover/ntp_sponsored_content_data.h"
#include "brave/components/ntp_background_images/browser/url_constants.h"
#include "brave/components/ntp_background_images/browser/view_counter_service.h"
#include "chrome/browser/profiles/profile.h"
#include "components/keyed_service/content/browser_context_dependency_manager.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/browser_thread.h"
#include "url/gurl.h"

#if BUILDFLAG(ENABLE_CUSTOM_BACKGROUND)
#include "brave/browser/ntp_background/brave_ntp_custom_background_service_factory.h"
#include "brave/browser/ntp_background/custom_background_file_manager.h"
#include "brave/browser/ntp_background/ntp_background_prefs.h"
#include "brave/components/ntp_background_images/browser/brave_ntp_custom_background_service.h"
#endif  // BUILDFLAG(ENABLE_CUSTOM_BACKGROUND)

using base::android::AttachCurrentThread;
using base::android::ConvertUTF8ToJavaString;
using base::android::JavaRef;
using base::android::ScopedJavaLocalRef;
using content::BrowserThread;
using ntp_background_images::ViewCounterServiceFactory;

namespace ntp_background_images {

NTPBackgroundImagesBridgeFactory::NTPBackgroundImagesBridgeFactory()
    : BrowserContextKeyedServiceFactory(
          "NTPBackgroundImagesBridge",
          BrowserContextDependencyManager::GetInstance()) {}
NTPBackgroundImagesBridgeFactory::~NTPBackgroundImagesBridgeFactory() {}

// static
NTPBackgroundImagesBridge* NTPBackgroundImagesBridgeFactory::GetForProfile(
    Profile* profile) {
  return static_cast<NTPBackgroundImagesBridge*>(
      GetInstance()->GetServiceForBrowserContext(profile, true));
}

// static
NTPBackgroundImagesBridgeFactory*
NTPBackgroundImagesBridgeFactory::GetInstance() {
  static base::NoDestructor<NTPBackgroundImagesBridgeFactory> instance;
  return instance.get();
}

std::unique_ptr<KeyedService>
NTPBackgroundImagesBridgeFactory::BuildServiceInstanceForBrowserContext(
    content::BrowserContext* context) const {
  return std::make_unique<NTPBackgroundImagesBridge>(
      Profile::FromBrowserContext(context));
}

bool NTPBackgroundImagesBridgeFactory::ServiceIsCreatedWithBrowserContext()
    const {
  return true;
}

}  // namespace ntp_background_images

NTPBackgroundImagesBridge::NTPBackgroundImagesBridge(Profile* profile)
    : profile_(profile),
      view_counter_service_(
          ViewCounterServiceFactory::GetForProfile(profile_)) {
  DCHECK_CURRENTLY_ON(BrowserThread::UI);

  java_object_.Reset(Java_NTPBackgroundImagesBridge_create(
      AttachCurrentThread(), reinterpret_cast<intptr_t>(this)));

  if (g_brave_browser_process->ntp_background_images_service()) {
    ntp_background_images_service_observation_.Observe(
        g_brave_browser_process->ntp_background_images_service());
  }

#if BUILDFLAG(ENABLE_CUSTOM_BACKGROUND)
  custom_background_file_manager_ =
      std::make_unique<CustomBackgroundFileManager>(profile_);
#endif  // BUILDFLAG(ENABLE_CUSTOM_BACKGROUND)
}

NTPBackgroundImagesBridge::~NTPBackgroundImagesBridge() {
  Java_NTPBackgroundImagesBridge_destroy(AttachCurrentThread(), java_object_);
}

static base::android::ScopedJavaLocalRef<jobject>
JNI_NTPBackgroundImagesBridge_GetInstance(JNIEnv* env,
                                          const JavaRef<jobject>& j_profile) {
  auto* profile = Profile::FromJavaObject(j_profile);
  return ntp_background_images::NTPBackgroundImagesBridgeFactory::GetInstance()
      ->GetForProfile(profile)
      ->GetJavaObject();
}

base::android::ScopedJavaLocalRef<jobject>
NTPBackgroundImagesBridge::GetJavaObject() {
  return base::android::ScopedJavaLocalRef<jobject>(java_object_);
}

void NTPBackgroundImagesBridge::WallpaperLogoClicked(
    JNIEnv* env,
    const base::android::JavaRef<jobject>& obj,
    const base::android::JavaRef<jstring>& jwallpaperId,
    const base::android::JavaRef<jstring>& jcreativeInstanceId,
    const base::android::JavaRef<jstring>& jdestinationUrl,
    int metricType) {
  DCHECK_CURRENTLY_ON(BrowserThread::UI);
  if (view_counter_service_) {
    view_counter_service_->RecordClickedAdEvent(
        base::android::ConvertJavaStringToUTF8(env, jwallpaperId),
        base::android::ConvertJavaStringToUTF8(env, jcreativeInstanceId),
        base::android::ConvertJavaStringToUTF8(env, jdestinationUrl),
        static_cast<brave_ads::mojom::NewTabPageAdMetricType>(metricType));
  }
}

base::android::ScopedJavaLocalRef<jobject>
NTPBackgroundImagesBridge::CreateWallpaper(const base::DictValue& data) {
  JNIEnv* env = AttachCurrentThread();

#if BUILDFLAG(ENABLE_CUSTOM_BACKGROUND)
  // A custom (user-selected) background: either a flat color, or an
  // uploaded image addressed by a `chrome://custom-wallpaper/<name>` URL
  // rather than a plain file path.
  if (auto* wallpaper_type =
          data.FindString(ntp_background_images::kWallpaperTypeKey)) {
    if (*wallpaper_type == "color") {
      // When random, |kWallpaperColorKey| holds a sentinel value (e.g.
      // "solid"), not a real color - desktop's WebUI picks a random color
      // itself in that case instead of rendering it directly. Let Java do the
      // equivalent pick.
      auto* color = data.FindString(ntp_background_images::kWallpaperColorKey);
      const bool random =
          data.FindBool(ntp_background_images::kWallpaperRandomKey)
              .value_or(false);
      return Java_NTPBackgroundImagesBridge_createColorWallpaper(
          env, ConvertUTF8ToJavaString(env, color ? *color : ""), random);
    }

    if (*wallpaper_type == "image") {
      std::string image_path;
      if (auto* url =
              data.FindString(ntp_background_images::kWallpaperURLKey)) {
        if (auto* custom_background_service =
                BraveNTPCustomBackgroundServiceFactory::GetForContext(
                    profile_)) {
          image_path = custom_background_service->GetImageFilePath(GURL(*url))
                           .AsUTF8Unsafe();
        }
      }
      return Java_NTPBackgroundImagesBridge_createWallpaper(
          env, ConvertUTF8ToJavaString(env, image_path),
          ConvertUTF8ToJavaString(env, ""), ConvertUTF8ToJavaString(env, ""));
    }
  }
#endif  // BUILDFLAG(ENABLE_CUSTOM_BACKGROUND)

  auto* image_path =
      data.FindString(ntp_background_images::kWallpaperFilePathKey);
  auto* author = data.FindString(ntp_background_images::kImageAuthorKey);
  auto* link = data.FindString(ntp_background_images::kImageLinkKey);

  return Java_NTPBackgroundImagesBridge_createWallpaper(
      env, ConvertUTF8ToJavaString(env, *image_path),
      ConvertUTF8ToJavaString(env, author ? *author : ""),
      ConvertUTF8ToJavaString(env, link ? *link : ""));
}

base::android::ScopedJavaLocalRef<jobject>
NTPBackgroundImagesBridge::CreateNewTabTakeoverWallpaper(
    const base::DictValue& data) {
  JNIEnv* env = AttachCurrentThread();

  auto* image_path =
      data.FindString(ntp_background_images::kWallpaperFilePathKey);
  auto* logo_image_path =
      data.FindStringByDottedPath(ntp_background_images::kLogoImagePath);
  if (!image_path || !logo_image_path) {
    return base::android::ScopedJavaLocalRef<jobject>();
  }

  auto focal_point_x =
      data.FindInt(ntp_background_images::kWallpaperFocalPointXKey).value_or(0);
  auto focal_point_y =
      data.FindInt(ntp_background_images::kWallpaperFocalPointYKey).value_or(0);
  auto* logo_destination_url = data.FindStringByDottedPath(
      ntp_background_images::kLogoDestinationURLPath);
  if (!logo_destination_url) {
    return base::android::ScopedJavaLocalRef<jobject>();
  }
  bool is_sponsored =
      data.FindBool(ntp_background_images::kIsSponsoredKey).value_or(false);
  auto* creative_instance_id =
      data.FindString(ntp_background_images::kCreativeInstanceIDKey);
  if (!creative_instance_id) {
    return base::android::ScopedJavaLocalRef<jobject>();
  }
  const std::string* wallpaper_id =
      data.FindString(ntp_background_images::kWallpaperIDKey);
  if (!wallpaper_id) {
    return base::android::ScopedJavaLocalRef<jobject>();
  }

  bool is_dynamic_new_tab_takeover = false;
  if (const std::string* wallpaper_type =
          data.FindString(ntp_background_images::kWallpaperTypeKey)) {
    is_dynamic_new_tab_takeover =
        *wallpaper_type ==
        ntp_background_images::kDynamicNewTabTakeoverWallpaperType;
  }

  brave_ads::mojom::NewTabPageAdMetricType metric_type =
      brave_ads::mojom::NewTabPageAdMetricType::kConfirmation;
  if (std::optional<int> value =
          data.FindInt(ntp_background_images::kWallpaperMetricTypeKey)) {
    metric_type = static_cast<brave_ads::mojom::NewTabPageAdMetricType>(*value);
  }

  const bool should_display_new_tab_takeover_disclosure =
      data.FindBool(
              ntp_background_images::kShouldDisplayNewTabTakeoverDisclosureKey)
          .value_or(true);

  view_counter_service_->RecordViewedAdEvent(
      *wallpaper_id, *creative_instance_id, metric_type);

  return Java_NTPBackgroundImagesBridge_createNewTabTakeoverWallpaper(
      env, ConvertUTF8ToJavaString(env, *image_path), focal_point_x,
      focal_point_y, ConvertUTF8ToJavaString(env, *logo_image_path),
      ConvertUTF8ToJavaString(env, *logo_destination_url), is_sponsored,
      ConvertUTF8ToJavaString(env, *creative_instance_id),
      ConvertUTF8ToJavaString(env, *wallpaper_id), is_dynamic_new_tab_takeover,
      static_cast<int>(metric_type),
      should_display_new_tab_takeover_disclosure);
}

void NTPBackgroundImagesBridge::GetCurrentWallpaper(
    JNIEnv* env,
    const JavaRef<jobject>& obj,
    const JavaRef<jobject>& jcallback,
    bool allow_sponsored_content) {
  DCHECK_CURRENTLY_ON(BrowserThread::UI);
  if (!view_counter_service_) {
    base::android::RunObjectCallbackAndroid(jcallback, /*wallpaper=*/nullptr);
    return;
  }

  base::android::ScopedJavaGlobalRef<jobject> callback(jcallback);
  view_counter_service_->GetCurrentWallpaperForDisplay(
      base::BindOnce(&NTPBackgroundImagesBridge::GetCurrentWallpaperCallback,
                     weak_ptr_factory_.GetWeakPtr(), std::move(callback)),
      allow_sponsored_content);
}

void NTPBackgroundImagesBridge::GetCurrentWallpaperCallback(
    base::android::ScopedJavaGlobalRef<jobject> callback,
    std::optional<base::DictValue> data) {
  DCHECK_CURRENTLY_ON(BrowserThread::UI);
  if (!data) {
    base::android::RunObjectCallbackAndroid(callback, /*wallpaper=*/nullptr);
    return;
  }

  view_counter_service_->RegisterPageView();

  const bool is_background =
      data->FindBool(ntp_background_images::kIsBackgroundKey).value_or(false);
  base::android::ScopedJavaLocalRef<jobject> wallpaper =
      is_background ? CreateWallpaper(*data)
                    : CreateNewTabTakeoverWallpaper(*data);
  base::android::RunObjectCallbackAndroid(callback, wallpaper);
}

#if BUILDFLAG(ENABLE_CUSTOM_BACKGROUND)
jint NTPBackgroundImagesBridge::GetSelectedBackgroundType(
    JNIEnv* env,
    const JavaRef<jobject>& obj) {
  return static_cast<jint>(NTPBackgroundPrefs(profile_->GetPrefs()).GetType());
}

base::android::ScopedJavaLocalRef<jstring>
NTPBackgroundImagesBridge::GetSelectedColor(JNIEnv* env,
                                            const JavaRef<jobject>& obj) {
  NTPBackgroundPrefs prefs(profile_->GetPrefs());
  if (!prefs.IsColorType() || prefs.ShouldUseRandomValue()) {
    return ConvertUTF8ToJavaString(env, "");
  }
  return ConvertUTF8ToJavaString(env, prefs.GetSelectedValue());
}

bool NTPBackgroundImagesBridge::ShouldUseRandomColor(
    JNIEnv* env,
    const JavaRef<jobject>& obj) {
  NTPBackgroundPrefs prefs(profile_->GetPrefs());
  return prefs.IsColorType() && prefs.ShouldUseRandomValue();
}

void NTPBackgroundImagesBridge::SelectBraveBackground(
    JNIEnv* env,
    const JavaRef<jobject>& obj) {
  NTPBackgroundPrefs(profile_->GetPrefs())
      .SetType(NTPBackgroundPrefs::Type::kBrave);
  Java_NTPBackgroundImagesBridge_onUpdated(env, java_object_);
}

void NTPBackgroundImagesBridge::SelectColorBackground(
    JNIEnv* env,
    const JavaRef<jobject>& obj,
    const JavaRef<jstring>& jcolor,
    bool random) {
  NTPBackgroundPrefs prefs(profile_->GetPrefs());
  prefs.SetType(NTPBackgroundPrefs::Type::kColor);
  prefs.SetShouldUseRandomValue(random);
  prefs.SetSelectedValue(
      random ? "solid" : base::android::ConvertJavaStringToUTF8(env, jcolor));
  Java_NTPBackgroundImagesBridge_onUpdated(env, java_object_);
}

void NTPBackgroundImagesBridge::SaveAndSelectCustomImage(
    JNIEnv* env,
    const JavaRef<jobject>& obj,
    const JavaRef<jstring>& jsource_file_path,
    const JavaRef<jobject>& jcallback) {
  base::android::ScopedJavaGlobalRef<jobject> callback(jcallback);
  base::FilePath source_file_path(
      base::android::ConvertJavaStringToUTF8(env, jsource_file_path));
  custom_background_file_manager_->SaveImage(
      source_file_path,
      base::BindOnce(&NTPBackgroundImagesBridge::OnCustomImageSaved,
                     weak_ptr_factory_.GetWeakPtr(), std::move(callback)));
}

void NTPBackgroundImagesBridge::OnCustomImageSaved(
    base::android::ScopedJavaGlobalRef<jobject> callback,
    const base::FilePath& saved_file_path) {
  if (saved_file_path.empty()) {
    base::android::RunBooleanCallbackAndroid(callback, false);
    return;
  }

  NTPBackgroundPrefs prefs(profile_->GetPrefs());
  const std::string file_name =
      CustomBackgroundFileManager::Converter(saved_file_path).To<std::string>();
  prefs.AddCustomImageToList(file_name);
  prefs.SetType(NTPBackgroundPrefs::Type::kCustomImage);
  prefs.SetShouldUseRandomValue(false);
  prefs.SetSelectedValue(file_name);
  Java_NTPBackgroundImagesBridge_onUpdated(AttachCurrentThread(), java_object_);
  base::android::RunBooleanCallbackAndroid(callback, true);
}
#endif  // BUILDFLAG(ENABLE_CUSTOM_BACKGROUND)

void NTPBackgroundImagesBridge::OnBackgroundImagesDataDidUpdate(
    ntp_background_images::NTPBackgroundImagesData* data) {
  JNIEnv* env = AttachCurrentThread();
  Java_NTPBackgroundImagesBridge_onUpdated(env, java_object_);
}

void NTPBackgroundImagesBridge::DeprecatedOnSponsoredContentDidUpdate(
    ntp_background_images::NTPSponsoredContentData* data) {
  JNIEnv* env = AttachCurrentThread();
  Java_NTPBackgroundImagesBridge_onUpdated(env, java_object_);
}

DEFINE_JNI(NTPBackgroundImagesBridge)
