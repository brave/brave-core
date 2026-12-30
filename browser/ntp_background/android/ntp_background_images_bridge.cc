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
#include "base/check_deref.h"
#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/no_destructor.h"
#include "base/task/sequenced_task_runner.h"
#include "base/values.h"
#include "brave/browser/brave_browser_process.h"
#include "brave/browser/ntp_background/view_counter_service_factory.h"
#include "brave/components/brave_ads/buildflags/buildflags.h"
#include "brave/components/brave_ads/core/mojom/brave_ads.mojom.h"
#include "brave/components/brave_referrals/browser/brave_referrals_service.h"
#include "brave/components/brave_rewards/core/buildflags/buildflags.h"
#include "brave/components/brave_stats/browser/brave_stats_updater_util.h"
#include "brave/components/ntp_background_images/browser/mojom/ntp_background_images.mojom.h"
#include "brave/components/ntp_background_images/browser/ntp_background_images_data.h"
#include "brave/components/ntp_background_images/browser/sponsored_content/new_tab_takeover/ntp_sponsored_content_data.h"
#include "brave/components/ntp_background_images/browser/sponsored_content/site/sponsored_sites_matching_util.h"
#include "brave/components/ntp_background_images/browser/sponsored_content/site/sponsored_sites_provider.h"
#include "brave/components/ntp_background_images/browser/url_constants.h"
#include "brave/components/ntp_background_images/browser/view_counter_service.h"
#include "brave/components/ntp_background_images/common/pref_names.h"
#include "chrome/browser/history/history_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "components/history/core/browser/history_service.h"
#include "components/keyed_service/content/browser_context_dependency_manager.h"
#include "components/keyed_service/core/service_access_type.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/browser_thread.h"
#include "third_party/jni_zero/default_conversions.h"
#include "url/android/gurl_android.h"
#include "url/gurl.h"

#if BUILDFLAG(ENABLE_BRAVE_ADS)
#include "brave/components/brave_ads/core/public/prefs/pref_names.h"
#endif  // BUILDFLAG(ENABLE_BRAVE_ADS)

#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
#include "brave/components/brave_rewards/core/pref_names.h"
#endif  // BUILDFLAG(ENABLE_BRAVE_REWARDS)

#include "brave/browser/ui/android/ntp_widgets/jni_headers/SponsoredSite_jni.h"
#include "chrome/android/chrome_jni_headers/NTPBackgroundImagesBridge_jni.h"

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
          BrowserContextDependencyManager::GetInstance()) {
  DependsOn(HistoryServiceFactory::GetInstance());
}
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

  history::HistoryService* const history_service =
      HistoryServiceFactory::GetForProfile(profile_,
                                           ServiceAccessType::EXPLICIT_ACCESS);
  if (!history_service) {
    return;
  }

  sponsored_sites_provider_ =
      std::make_unique<ntp_background_images::SponsoredSitesProvider>(
          CHECK_DEREF(profile_->GetPrefs()),
          g_brave_browser_process->ntp_background_images_service(),
          *history_service);
  const base::RepeatingClosure sponsored_sites_updated_callback =
      base::BindRepeating(
          &NTPBackgroundImagesBridge::SponsoredSitesUpdatedCallback,
          weak_ptr_factory_.GetWeakPtr());
  sponsored_sites_provider_->SetSitesUpdatedCallback(
      sponsored_sites_updated_callback);

  pref_change_registrar_.Init(profile_->GetPrefs());
  pref_change_registrar_.Add(
      ntp_background_images::prefs::kNewTabPageShowBackgroundImage,
      sponsored_sites_updated_callback);
#if BUILDFLAG(ENABLE_BRAVE_ADS)
  pref_change_registrar_.Add(brave_ads::prefs::kSponsoredEnabled,
                             sponsored_sites_updated_callback);
#endif  // BUILDFLAG(ENABLE_BRAVE_ADS)
#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
  pref_change_registrar_.Add(brave_rewards::prefs::kExternalWalletType,
                             sponsored_sites_updated_callback);
#endif  // BUILDFLAG(ENABLE_BRAVE_REWARDS)
}

NTPBackgroundImagesBridge::~NTPBackgroundImagesBridge() {
  Java_NTPBackgroundImagesBridge_destroy(AttachCurrentThread(), java_object_);
}

static base::android::ScopedJavaLocalRef<jobject>
JNI_NTPBackgroundImagesBridge_GetInstance(JNIEnv* env,
                                          const JavaRef<jobject>& j_profile) {
  auto* profile = Profile::FromJavaObject(j_profile);
  NTPBackgroundImagesBridge* const bridge =
      ntp_background_images::NTPBackgroundImagesBridgeFactory::GetInstance()
          ->GetForProfile(profile);
  if (!bridge) {
    return nullptr;
  }
  return bridge->GetJavaObject();
}

base::android::ScopedJavaLocalRef<jobject>
NTPBackgroundImagesBridge::GetJavaObject() {
  return base::android::ScopedJavaLocalRef<jobject>(java_object_);
}

void NTPBackgroundImagesBridge::Shutdown() {
  weak_ptr_factory_.InvalidateWeakPtrs();
  pref_change_registrar_.RemoveAll();
  sponsored_sites_provider_.reset();
  ntp_background_images_service_observation_.Reset();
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

void NTPBackgroundImagesBridge::GetSponsoredSitesForTopSites(
    JNIEnv* env,
    const JavaRef<jobject>& obj,
    const std::vector<GURL>& top_sites,
    const JavaRef<jobject>& jcallback) {
  DCHECK_CURRENTLY_ON(BrowserThread::UI);
  base::android::ScopedJavaGlobalRef<jobject> callback(jcallback);
  if (!sponsored_sites_provider_) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(
            &NTPBackgroundImagesBridge::GetSponsoredSitesForTopSitesCallback,
            weak_ptr_factory_.GetWeakPtr(), std::move(callback), top_sites,
            std::vector<ntp_background_images::mojom::SponsoredSitePtr>()));
    return;
  }

  sponsored_sites_provider_->GetSites(base::BindOnce(
      &NTPBackgroundImagesBridge::GetSponsoredSitesForTopSitesCallback,
      weak_ptr_factory_.GetWeakPtr(), std::move(callback), top_sites));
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

void NTPBackgroundImagesBridge::GetSponsoredSitesForTopSitesCallback(
    base::android::ScopedJavaGlobalRef<jobject> callback,
    const std::vector<GURL>& top_sites,
    std::vector<ntp_background_images::mojom::SponsoredSitePtr>
        sponsored_sites) {
  DCHECK_CURRENTLY_ON(BrowserThread::UI);
  JNIEnv* env = AttachCurrentThread();

  std::vector<ScopedJavaLocalRef<jobject>> java_sponsored_sites;
  ntp_background_images::NTPBackgroundImagesService* const
      background_images_service =
          g_brave_browser_process->ntp_background_images_service();
  if (background_images_service) {
    for (const auto& [sponsored_site, replaced_top_sites] :
         ntp_background_images::GetSponsoredSitesForTopSites(
             std::move(sponsored_sites), top_sites)) {
      std::optional<base::FilePath> image_file_path =
          background_images_service->MaybeGetSponsoredSiteImageFilePath(
              *sponsored_site);
      if (!image_file_path) {
        continue;
      }

      java_sponsored_sites.push_back(Java_SponsoredSite_Constructor(
          env, sponsored_site->title, sponsored_site->ad_disclosure,
          GURL(sponsored_site->target_url), image_file_path->value(),
          replaced_top_sites));
    }
  }

  base::android::RunObjectCallbackAndroid(
      callback, jni_zero::ToJniList(env, java_sponsored_sites));
}

void NTPBackgroundImagesBridge::SponsoredSitesUpdatedCallback() {
  DCHECK_CURRENTLY_ON(BrowserThread::UI);
  Java_NTPBackgroundImagesBridge_onSponsoredSitesUpdated(AttachCurrentThread(),
                                                         java_object_);
}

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
