/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/misc_metrics/process_misc_metrics.h"

#include <memory>

#include "base/feature_list.h"
#include "base/metrics/histogram_macros.h"
#include "brave/browser/brave_browser_process.h"
#include "brave/browser/misc_metrics/captcha/public/captcha_metrics_service.h"
#include "brave/browser/misc_metrics/doh_metrics.h"
#include "brave/browser/misc_metrics/media_session_metrics_impl.h"
#include "brave/browser/misc_metrics/uptime_monitor_impl.h"
#include "brave/browser/serp_metrics/serp_metrics_p3a.h"
#include "brave/components/constants/pref_names.h"
#include "brave/components/misc_metrics/default_browser_monitor.h"
#include "brave/components/misc_metrics/features.h"
#include "brave/components/misc_metrics/image_metadata_stripper_metrics.h"
#include "chrome/browser/profiles/profile.h"
#include "components/page_load_metrics/browser/page_load_metrics_observer.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/pref_service.h"
#if !BUILDFLAG(IS_ANDROID)
#include "brave/browser/misc_metrics/default_browser_monitor_delegate_impl.h"
#include "brave/browser/misc_metrics/vertical_tab_metrics.h"
#include "brave/components/misc_metrics/menu_metrics.h"
#include "brave/components/misc_metrics/new_tab_metrics.h"
#include "brave/components/misc_metrics/split_view_metrics.h"
#else
#include "brave/components/misc_metrics/privacy_hub_metrics.h"
#include "brave/components/misc_metrics/tab_metrics.h"
#endif

namespace misc_metrics {

ProcessMiscMetrics::ProcessMiscMetrics(PrefService* local_state)
    : local_state_(local_state) {
  pref_change_registrar_.Init(local_state);
  pref_change_registrar_.Add(
      kWidevineEnabled,
      base::BindRepeating(&ProcessMiscMetrics::ReportSimpleMetrics,
                          base::Unretained(this)));

#if !BUILDFLAG(IS_ANDROID)
  menu_metrics_ = std::make_unique<MenuMetrics>(local_state);
  new_tab_metrics_ = std::make_unique<NewTabMetrics>(local_state);
  vertical_tab_metrics_ = std::make_unique<VerticalTabMetrics>(local_state);
  split_view_metrics_ = std::make_unique<SplitViewMetrics>(local_state);
  default_browser_monitor_ = std::make_unique<DefaultBrowserMonitor>(
      std::make_unique<DefaultBrowserMonitorDelegateImpl>(local_state));
  default_browser_monitor_->Start();
#else
  default_browser_monitor_ = std::make_unique<DefaultBrowserMonitor>();
  privacy_hub_metrics_ = std::make_unique<PrivacyHubMetrics>(local_state);
  tab_metrics_ = std::make_unique<TabMetrics>(local_state);
#endif
  if (base::FeatureList::IsEnabled(features::kCaptchaMetricsCollection)) {
    captcha_metrics_service_ =
        std::make_unique<CaptchaMetricsService>(local_state);
  }
  image_metadata_stripper_metrics_ =
      std::make_unique<ImageMetadataStripperMetrics>(local_state);
  doh_metrics_ = std::make_unique<DohMetrics>(local_state);
  uptime_monitor_ = std::make_unique<UptimeMonitorImpl>(local_state);
  media_session_metrics_ = std::make_unique<MediaSessionMetricsImpl>(
      local_state, uptime_monitor_.get());
  serp_metrics_p3a_ =
      std::make_unique<serp_metrics::SerpMetricsP3A>(*local_state);

  ReportSimpleMetrics();
}

ProcessMiscMetrics::~ProcessMiscMetrics() = default;

#if !BUILDFLAG(IS_ANDROID)
MenuMetrics* ProcessMiscMetrics::menu_metrics() {
  return menu_metrics_.get();
}

NewTabMetrics* ProcessMiscMetrics::new_tab_metrics() {
  return new_tab_metrics_.get();
}

VerticalTabMetrics* ProcessMiscMetrics::vertical_tab_metrics() {
  return vertical_tab_metrics_.get();
}

SplitViewMetrics* ProcessMiscMetrics::split_view_metrics() {
  return split_view_metrics_.get();
}
#else
PrivacyHubMetrics* ProcessMiscMetrics::privacy_hub_metrics() {
  return privacy_hub_metrics_.get();
}

TabMetrics* ProcessMiscMetrics::tab_metrics() {
  return tab_metrics_.get();
}
#endif

DefaultBrowserMonitor* ProcessMiscMetrics::default_browser_monitor() {
  return default_browser_monitor_.get();
}

UptimeMonitorImpl* ProcessMiscMetrics::uptime_monitor() {
  return uptime_monitor_.get();
}

MediaSessionMetricsImpl* ProcessMiscMetrics::media_session_metrics() {
  return media_session_metrics_.get();
}

CaptchaMetricsService* ProcessMiscMetrics::captcha_metrics_service() {
  return captcha_metrics_service_.get();
}

ImageMetadataStripperMetrics*
ProcessMiscMetrics::image_metadata_stripper_metrics() {
  return image_metadata_stripper_metrics_.get();
}

serp_metrics::SerpMetricsP3A* ProcessMiscMetrics::serp_metrics_p3a() {
  return serp_metrics_p3a_.get();
}

Web3Metrics& ProcessMiscMetrics::web3_metrics() {
  return web3_metrics_;
}

void ProcessMiscMetrics::ReportSimpleMetrics() {
  UMA_HISTOGRAM_BOOLEAN(kWidevineEnabledHistogramName,
                        local_state_->GetBoolean(kWidevineEnabled));
}

void ProcessMiscMetrics::RegisterPrefs(PrefRegistrySimple* registry) {
#if !BUILDFLAG(IS_ANDROID)
  MenuMetrics::RegisterPrefs(registry);
  NewTabMetrics::RegisterPrefs(registry);
  VerticalTabMetrics::RegisterPrefs(registry);
  SplitViewMetrics::RegisterPrefs(registry);
#else
  PrivacyHubMetrics::RegisterPrefs(registry);
  TabMetrics::RegisterPrefs(registry);
#endif
  CaptchaMetricsService::RegisterPrefs(registry);
  ImageMetadataStripperMetrics::RegisterPrefs(registry);
  DohMetrics::RegisterPrefs(registry);
  MediaSessionMetricsImpl::RegisterPrefs(registry);
  UptimeMonitorImpl::RegisterPrefs(registry);
  serp_metrics::SerpMetricsP3A::RegisterPrefs(registry);
}

}  // namespace misc_metrics

std::unique_ptr<page_load_metrics::PageLoadMetricsObserverInterface>
BraveCreateCaptchaPageLoadMetricsObserver(Profile* profile) {
  if (!g_brave_browser_process ||
      !g_brave_browser_process->process_misc_metrics()) {
    return nullptr;
  }

  misc_metrics::CaptchaMetricsService* service =
      g_brave_browser_process->process_misc_metrics()
          ->captcha_metrics_service();
  if (!service) {
    return nullptr;
  }

  return service->CreatePageLoadMetricsObserver(profile);
}
