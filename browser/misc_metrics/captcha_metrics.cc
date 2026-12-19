/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/misc_metrics/captcha_metrics.h"

#include <array>
#include <optional>
#include <string_view>
#include <utility>

#include "base/check.h"
#include "base/functional/bind.h"
#include "base/memory/ptr_util.h"
#include "base/notreached.h"
#include "base/time/time.h"
#include "base/values.h"
#include "brave/browser/brave_browser_process.h"
#include "brave/browser/brave_stats/brave_stats_updater_params.h"
#include "brave/browser/misc_metrics/captcha_metrics_report.h"
#include "brave/browser/misc_metrics/captcha_rate_metrics.h"
#include "brave/browser/misc_metrics/process_misc_metrics.h"
#include "brave/components/misc_metrics/pref_names.h"
#include "brave/components/p3a_utils/bucket.h"
#include "brave/components/p3a_utils/custom_attributes.h"
#include "chrome/browser/page_load_metrics/observers/captcha_provider_manager.h"
#include "chrome/browser/profiles/profile.h"
#include "components/page_load_metrics/browser/page_load_metrics_observer.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/browser_thread.h"
#include "content/public/browser/global_request_id.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/page.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace misc_metrics {

// This holds the various histogram names we will upload to p3a, and, the key of
// the provider dictionary we write to local state which contains the count.
struct CaptchaProviderMetricDetails {
  // This corresponds to the histogram names outlined in captcha_metrics.h.
  // New histograms must be added here.
  const char* total_histogram_name;
  const char* user_activated_histogram_name;

  // This corresponds to the root key for captcha providers which will hold the
  // dictionary with corresponding counts. See kCaptchaDictValueTotalKey and
  // kCaptchaDictValueUserActivatedKey.
  const char* provider_dict_root_key;
};

namespace {
// kMiscMetricsCaptchaDictionaryPref "brave.misc_metrics.captcha_dict" is the
// root dictionary that we write to the local state whose values contains
// another dictionary where the "key" corresponds to the captcha provider we
// support collecting metrics on, and the value corresponds to the various
// counts we are interested to record.
//
//  "captcha_dict" : {
//      "all" : {"total" : total_count, "user_activated":
//      user_activated_count},
//      "google" : {"total" : total_count, "user_activated":
//      user_activated_count},
//      "cloudflare" : {"total" : total_count, "user_activated":
//      user_activated_count},
//      "hcaptcha" : {"total" : total_count, "user_activated":
//      user_activated_count}
// }
inline constexpr char kCaptchaAllProvidersDictKey[] = "all";
inline constexpr char kCaptchaGoogleDictKey[] = "google";
inline constexpr char kCaptchaCloudflareDictKey[] = "cloudflare";
inline constexpr char kCaptchaHcaptchaDictKey[] = "hcaptcha";
// These keys corresponds to the keys of the inner dictionary corresponding to a
// provider.
inline constexpr char kCaptchaDictValueTotalKey[] = "total";
inline constexpr char kCaptchaDictValueUserActivatedKey[] = "user_activated";
constexpr char kCloudflareJavascriptDetectionPath[] =
    "/cdn-cgi/challenge-platform/";
constexpr base::TimeDelta kReportInterval = base::Days(1);
// 0, 1, 2, 3-5, 6-10, 11+
constexpr int kCaptchaCountBuckets[] = {0, 1, 2, 5, 10};
constexpr auto kCaptchaProvidersToReport =
    std::to_array<CaptchaProviderMetricDetails>({
        {
            kCaptchaTotalCountHistogramName,
            kCaptchaTotalCountUserActivatedHistogramName,
            kCaptchaAllProvidersDictKey,
        },
        {
            kCaptchaGoogleCountHistogramName,
            kCaptchaGoogleCountUserActivatedHistogramName,
            kCaptchaGoogleDictKey,
        },
        {
            kCaptchaCloudflareCountHistogramName,
            kCaptchaCloudflareCountUserActivatedHistogramName,
            kCaptchaCloudflareDictKey,
        },
        {
            kCaptchaHCaptchaCountHistogramName,
            kCaptchaHCaptchaCountUserActivatedHistogramName,
            kCaptchaHcaptchaDictKey,
        },
    });

// Whether the profile is supported to allow captcha metrics collection
bool IsSupportedForProfile(Profile* profile) {
  return profile &&
         (profile->IsRegularProfile() || profile->IsIncognitoProfile());
}
}  // namespace

class BraveCaptchaPageLoadMetricsObserver
    : public page_load_metrics::PageLoadMetricsObserver {
 public:
  explicit BraveCaptchaPageLoadMetricsObserver(CaptchaMetrics* captcha_metrics)
      : captcha_metrics_(captcha_metrics) {}

 private:
  ObservePolicy OnPrerenderStart(content::NavigationHandle*,
                                 const GURL&) override {
    // Brave disables prerender. If this runs, captcha metrics need a real
    // prerender policy instead of ignoring the page.
    DCHECK(false) << "OnPrerenderStart called; prerender is disabled in Brave.";
    return STOP_OBSERVING;
  }

  ObservePolicy OnFencedFramesStart(content::NavigationHandle*,
                                    const GURL&) override {
    // Brave disables fenced frames. If this runs, captcha metrics need a real
    // fenced-frame policy instead of ignoring the page.
    DCHECK(false)
        << "OnFencedFramesStart called; fenced frames are disabled in Brave.";
    return STOP_OBSERVING;
  }

  // Full-page captchas loaded in the top level frame.
  ObservePolicy OnCommit(
      content::NavigationHandle* navigation_handle) override {
    // Page-load denominator for interactive rate metrics.
    if (!navigation_handle->IsSameDocument() &&
        navigation_handle->GetURL().SchemeIsHTTPOrHTTPS()) {
      if (content::WebContents* web_contents = GetDelegate().GetWebContents()) {
        captcha_metrics_->rate_metrics_->RecordPageLoad(
            Profile::FromBrowserContext(web_contents->GetBrowserContext()),
            navigation_handle->GetURL());
      }
    }

    captcha_metrics_->MaybeRecordCaptchaForUrl(navigation_handle->GetURL(),
                                               /*is_user_activated= */ false);
    return CONTINUE_OBSERVING;
  }

  // Captcha's loaded in a subframe.
  void OnDidFinishSubFrameNavigation(
      content::NavigationHandle* navigation_handle) override {
    if (!navigation_handle->HasCommitted()) {
      return;
    }

    // Check if the mainframe already has a captcha provider, if so then skip
    // recording for embedded iframes. This is the situation where we are on
    // a fullpage captcha which may embed iframes with the same origin. We would
    // not want to double count here.
    if (page_load_metrics::CaptchaProviderManager::GetInstance()
            ->GetCaptchaProviderForUrl(GetDelegate().GetUrl())
            .has_value()) {
      return;
    }
    captcha_metrics_->MaybeRecordCaptchaForUrl(navigation_handle->GetURL(),
                                               /*is_user_activated= */ false);
  }

  void FrameReceivedUserActivation(
      content::RenderFrameHost* render_frame_host) override {
    // This helps to avoid re-recording the metrics on other user activation
    // input like mouse events. We don't explicitly check the click event as
    // it's not straightforward to isolate that. However, simply checking on a
    // general user activation should be good enough to detect captcha checks
    // which required user to interact with the frame.
    if (recorded_user_activation_) {
      return;
    }

    const GURL url = render_frame_host->GetLastCommittedURL();
    std::optional<page_load_metrics::CaptchaProvider> captcha_provider =
        page_load_metrics::CaptchaProviderManager::GetInstance()
            ->GetCaptchaProviderForUrl(url);
    if (captcha_provider.has_value()) {
      recorded_user_activation_ = true;
      captcha_metrics_->MaybeRecordCaptchaForUrl(url,
                                                 /*is_user_activated= */ true);
      if (content::WebContents* web_contents =
              content::WebContents::FromRenderFrameHost(render_frame_host)) {
        captcha_metrics_->rate_metrics_->RecordUserActivatedCaptcha(
            Profile::FromBrowserContext(web_contents->GetBrowserContext()),
            web_contents->GetLastCommittedURL());
      }
    }
  }

  bool recorded_user_activation_ = false;
  raw_ptr<CaptchaMetrics> captcha_metrics_;
};

CaptchaMetrics::CloudflareJsDetectionTabHelper::CloudflareJsDetectionTabHelper(
    tabs::TabInterface& tab,
    CaptchaMetrics* captcha_metrics)
    : tabs::ContentsObservingTabFeature(tab),
      captcha_metrics_(captcha_metrics) {}

CaptchaMetrics::CloudflareJsDetectionTabHelper::
    ~CloudflareJsDetectionTabHelper() = default;

// static
std::unique_ptr<CaptchaMetrics::CloudflareJsDetectionTabHelper>
CaptchaMetrics::CloudflareJsDetectionTabHelper::MaybeCreate(
    tabs::TabInterface& tab) {
  content::WebContents* web_contents = tab.GetContents();
  CHECK(web_contents);

  Profile* profile =
      Profile::FromBrowserContext(web_contents->GetBrowserContext());
  if (!IsSupportedForProfile(profile)) {
    return nullptr;
  }

  if (!g_brave_browser_process ||
      !g_brave_browser_process->process_misc_metrics()) {
    return nullptr;
  }

  CaptchaMetrics* captcha_metrics =
      g_brave_browser_process->process_misc_metrics()->captcha_metrics();
  if (!captcha_metrics) {
    return nullptr;
  }

  return base::WrapUnique(
      new CloudflareJsDetectionTabHelper(tab, captcha_metrics));
}

void CaptchaMetrics::CloudflareJsDetectionTabHelper::ResourceLoadComplete(
    content::RenderFrameHost*,
    const content::GlobalRequestID&,
    const GURL& original_url,
    const blink::mojom::ResourceLoadInfo&) {
  if (!original_url.path().contains(kCloudflareJavascriptDetectionPath) ||
      last_recorded_main_frame_origin_.has_value()) {
    return;
  }

  // A committed frame whose URL matches a provider is already recorded by
  // BraveCaptchaPageLoadMetricsObserver, and this callback also sees that
  // document request. Same-origin javascript-detection scripts do not match a
  // provider.
  if (page_load_metrics::CaptchaProviderManager::GetInstance()
          ->GetCaptchaProviderForUrl(original_url)
          .has_value()) {
    return;
  }

  // This helps to prevent over counting when the same origin redirects to
  // another resource which can trigger PrimaryPageChanged.
  last_recorded_main_frame_origin_ =
      web_contents()->GetPrimaryMainFrame()->GetLastCommittedOrigin();
  captcha_metrics_->MaybeRecordCaptchaForUrl(original_url,
                                             /*is_user_activated=*/false);
}

void CaptchaMetrics::CloudflareJsDetectionTabHelper::PrimaryPageChanged(
    content::Page& page) {
  const url::Origin new_origin =
      page.GetMainDocument().GetLastCommittedOrigin();
  // A detection was already recorded for this origin. A same-origin navigation
  // re-triggers ResourceLoadComplete for the detection scripts, so keep the
  // origin to avoid overcounting.
  if (last_recorded_main_frame_origin_.has_value() &&
      new_origin.IsSameOriginWith(last_recorded_main_frame_origin_.value())) {
    return;
  }
  last_recorded_main_frame_origin_.reset();
  tabs::ContentsObservingTabFeature::PrimaryPageChanged(page);
}

void CaptchaMetrics::CloudflareJsDetectionTabHelper::OnDiscardContents(
    tabs::TabInterface* tab,
    content::WebContents* old_contents,
    content::WebContents* new_contents) {
  last_recorded_main_frame_origin_.reset();
  tabs::ContentsObservingTabFeature::OnDiscardContents(tab, old_contents,
                                                       new_contents);
}

CaptchaMetrics::CaptchaMetrics(PrefService* local_state,
                               std::unique_ptr<CaptchaRateMetrics> rate_metrics)
    : rate_metrics_(std::move(rate_metrics)), local_state_(local_state) {
  CHECK(rate_metrics_);
  MaybeReport();
}

CaptchaMetrics::~CaptchaMetrics() = default;

// static
void CaptchaMetrics::RegisterPrefs(PrefRegistrySimple* registry) {
  registry->RegisterDictionaryPref(kMiscMetricsCaptchaDictionaryPref, {});
  registry->RegisterTimePref(kMiscMetricsCaptchaLastRecordTime, {});
  CaptchaRateMetrics::RegisterPrefs(registry);
}

// static
std::unique_ptr<page_load_metrics::PageLoadMetricsObserverInterface>
CaptchaMetrics::CreatePageLoadMetricsObserver(Profile* profile) {
  if (!IsSupportedForProfile(profile)) {
    return nullptr;
  }

  if (!g_brave_browser_process ||
      !g_brave_browser_process->process_misc_metrics() ||
      !g_brave_browser_process->process_misc_metrics()->captcha_metrics()) {
    return nullptr;
  }

  EnsureDefaultCaptchaProviders();
  return std::make_unique<BraveCaptchaPageLoadMetricsObserver>(
      g_brave_browser_process->process_misc_metrics()->captcha_metrics());
}

// static
void CaptchaMetrics::EnsureDefaultCaptchaProviders() {
  auto* manager = page_load_metrics::CaptchaProviderManager::GetInstance();
  if (!manager->empty()) {
    return;
  }
  // List taken from Chromium's Captcha Providers component. Brave blocks that
  // CRX, so load the same URL patterns locally.
  //
  // Note, we differ from the upstream by not intercepting the bframe for
  // Google's recaptcha. This is done to avoid double counting in
  // OnDidFinishSubFrameNavigation. Recaptcha embeds two widgets - 1) not a
  // robot checkbox (which gets loaded via /anchor) and the 3x3 image tiles
  // (loaded via /bframe). Therefore, hooking only on the "/anchor" is enough
  // for the current use-case.
  manager->SetCaptchaProviders({
      "*google.com/recaptcha/api2/anchor",
      "*google.com/recaptcha/enterprise/anchor",
      "*recaptcha.net/recaptcha/api2/anchor",
      "*recaptcha.net/recaptcha/enterprise/anchor",
      "*hcaptcha.com/captcha/*",
      "*challenges.cloudflare.com/*",
  });
}

void CaptchaMetrics::MaybeRecordCaptchaForUrl(const GURL& url,
                                              const bool is_user_activated) {
  // ScopedDictPrefUpdate needs to be run on UI thread.
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);

  std::optional<page_load_metrics::CaptchaProvider> captcha_provider =
      page_load_metrics::CaptchaProviderManager::GetInstance()
          ->GetCaptchaProviderForUrl(url);

  // Provider patterns only match challenges.cloudflare.com frame URLs.
  // Javascript detections are same-origin scripts under this path.
  if (!captcha_provider.has_value()) {
    if (!url.path().contains(kCloudflareJavascriptDetectionPath)) {
      return;
    }
    captcha_provider = page_load_metrics::CaptchaProvider::kCloudflareTurnstile;
  }

  ScopedDictPrefUpdate update(local_state_, kMiscMetricsCaptchaDictionaryPref);
  auto increment = [&update, is_user_activated](std::string_view provider_key) {
    base::DictValue* provider = update->EnsureDict(provider_key);
    const char* count_key = is_user_activated
                                ? kCaptchaDictValueUserActivatedKey
                                : kCaptchaDictValueTotalKey;
    provider->Set(count_key, provider->FindInt(count_key).value_or(0) + 1);
  };

  increment(kCaptchaAllProvidersDictKey);

  switch (*captcha_provider) {
    case page_load_metrics::CaptchaProvider::kReCaptcha:
      increment(kCaptchaGoogleDictKey);
      return;
    case page_load_metrics::CaptchaProvider::kCloudflareTurnstile:
      increment(kCaptchaCloudflareDictKey);
      return;
    case page_load_metrics::CaptchaProvider::kHCaptcha:
      increment(kCaptchaHcaptchaDictKey);
      return;
    case page_load_metrics::CaptchaProvider::kUnknown:
      return;
  }

  NOTREACHED();
}

void CaptchaMetrics::MaybeReport() {
  MaybeReportAndReschedule(
      local_state_, kMiscMetricsCaptchaLastRecordTime, kReportInterval,
      report_timer_,
      base::BindRepeating(&CaptchaMetrics::MaybeReport, base::Unretained(this)),
      kMiscMetricsCaptchaDictionaryPref, [this]() {
        for (const auto& provider : kCaptchaProvidersToReport) {
          MaybeReportProvider(provider);
        }
      });
}

void CaptchaMetrics::MaybeReportProvider(
    const CaptchaProviderMetricDetails& provider_details) {
  const base::DictValue& counts =
      local_state_->GetDict(kMiscMetricsCaptchaDictionaryPref);

  const base::DictValue* provider =
      counts.FindDict(provider_details.provider_dict_root_key);
  if (!provider) {
    return;
  }

  const int total = provider->FindInt(kCaptchaDictValueTotalKey).value_or(0);
  p3a_utils::SetCustomAttribute(
      kCaptchaCustomAttributeBotName,
      brave_stats::IsHeadlessOrAutomationMode() ? "true" : "false");
  if (total > 0) {
    p3a_utils::RecordToHistogramBucket(provider_details.total_histogram_name,
                                       kCaptchaCountBuckets, total);
  }

  const int user_activated =
      provider->FindInt(kCaptchaDictValueUserActivatedKey).value_or(0);
  if (user_activated > 0) {
    p3a_utils::RecordToHistogramBucket(
        provider_details.user_activated_histogram_name, kCaptchaCountBuckets,
        user_activated);
  }
}

}  // namespace misc_metrics

std::unique_ptr<page_load_metrics::PageLoadMetricsObserverInterface>
BraveCreateCaptchaPageLoadMetricsObserver(Profile* profile) {
  return misc_metrics::CaptchaMetrics::CreatePageLoadMetricsObserver(profile);
}
