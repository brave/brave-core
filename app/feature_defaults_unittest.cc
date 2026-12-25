/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "base/debug/debugging_buildflags.h"
#include "base/feature_list.h"
#include "base/features.h"
#include "chrome/browser/browser_features.h"
#include "chrome/browser/devtools/features.h"
#include "chrome/browser/glic/public/features.h"
#include "chrome/browser/glic/public/provider_features.h"
#include "chrome/browser/policy/policy_util.h"
#include "chrome/browser/preloading/preloading_features.h"
#include "chrome/browser/ttc/core/features.h"
#include "chrome/browser/ui/omnibox/omnibox_next_features.h"
#include "chrome/browser/ui/ui_features.h"
#include "chrome/common/chrome_features.h"
#include "components/attribution_reporting/features.h"
#include "components/autofill/core/common/autofill_debug_features.h"
#include "components/autofill/core/common/autofill_features.h"
#include "components/autofill/core/common/autofill_payments_features.h"
#include "components/browser_actuator/public/features.h"
#include "components/commerce/core/commerce_feature_list.h"
#include "components/compose/core/browser/compose_features.h"
#include "components/content_settings/core/common/features.h"
#include "components/contextual_tasks/public/features.h"
#include "components/critical_actions/core/browser/features.h"
#include "components/facilitated_payments/core/features/features.h"
#include "components/feature_engagement/public/feature_constants.h"
#include "components/heap_profiling/in_process/heap_profiler_parameters.h"
#include "components/history/core/browser/features.h"
#include "components/history_clusters/core/features.h"
#include "components/lens/lens_features.h"
#include "components/manta/features.h"
#include "components/metrics/metrics_features.h"
#include "components/metrics/private_metrics/private_metrics_features.h"
#include "components/metrics/structured/structured_metrics_features.h"
#include "components/multistep_filter/core/features.h"
#include "components/network_time/network_time_tracker.h"
#include "components/ntp_tiles/features.h"
#include "components/omnibox/browser/aim_eligibility_service_features.h"
#include "components/omnibox/common/omnibox_features.h"
#include "components/one_time_tokens/core/common/one_time_token_features.h"
#include "components/optimization_guide/core/delivery/prediction_model_component_configs.h"
#include "components/optimization_guide/core/optimization_guide_features.h"
#include "components/page_info/core/features.h"
#include "components/passage_embeddings/core/passage_embeddings_features.h"
#include "components/password_manager/core/browser/features/password_features.h"
#include "components/performance_manager/public/features.h"
#include "components/permissions/features.h"
#include "components/private_ai/features.h"
#include "components/private_insights/private_insights_features.h"
#include "components/safe_browsing/core/common/features.h"
#include "components/search/ntp_features.h"
#include "components/search_engines/search_engine_choice/search_engine_choice_switches.h"
#include "components/search_engines/search_engines_switches.h"
#include "components/segmentation_platform/public/features.h"
#include "components/shared_highlighting/core/common/shared_highlighting_features.h"
#include "components/signin/public/base/signin_buildflags.h"
#include "components/signin/public/base/signin_switches.h"
#include "components/site_token_provider/features.h"
#include "components/skills/features.h"
#include "components/stream_transport/internal/features.h"
#include "components/subresource_filter/core/common/common_features.h"
#include "components/sync/base/features.h"
#include "components/universal_optout/features.h"
#include "components/user_education/common/user_education_features.h"
#include "components/webapps/browser/features.h"
#include "content/common/features.h"
#include "content/public/common/btm_utils.h"
#include "content/public/common/buildflags.h"
#include "content/public/common/content_features.h"
#include "extensions/buildflags/buildflags.h"
#include "gpu/config/gpu_finch_features.h"
#include "media/base/media_switches.h"
#include "net/base/features.h"
#include "pdf/buildflags.h"
#include "services/network/public/cpp/features.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/blink/public/common/features.h"
#include "ui/accessibility/accessibility_features.h"
#include "ui/base/ui_base_features.h"

#if BUILDFLAG(IS_ANDROID)
#include "android_webview/common/aw_features.h"
#include "chrome/browser/flags/android/chrome_feature_list.h"
#include "components/feed/feed_feature_list.h"
#include "components/security_interstitials/core/features.h"
#else
#include "chrome/browser/child_module/features.h"
#include "chrome/browser/default_browser/default_browser_features.h"
#include "chrome/browser/enterprise/data_protection/data_protection_features.h"
#include "chrome/browser/password_manager/password_change/features.h"
#include "chrome/browser/ui/toasts/toast_features.h"
#include "chrome/browser/ui/views/desktop_capture/desktop_media_picker_views.h"
#include "components/device_signals/core/common/signals_features.h"
#include "components/enterprise/connectors/core/features.h"
#include "components/password_manager/core/common/remote_actor/remote_actor_features.h"
#include "components/translate/core/common/translate_util.h"
#include "services/device/public/cpp/device_features.h"
#endif

#if BUILDFLAG(ENABLE_EXTENSIONS_CORE)
#include "extensions/common/extension_features.h"
#endif

#if BUILDFLAG(IS_WIN)
#include "chrome/browser/startup/startup_features.h"
#endif

#if BUILDFLAG(ENABLE_SCREEN_CAPTURE)
#include "chrome/browser/media/webrtc/display_media_access_handler.h"
#endif

#if BUILDFLAG(ENABLE_PDF)
#include "pdf/pdf_features.h"
#endif

namespace {

void ExpectCompileOverriddenFeatureDefault(const base::Feature& feature,
                                           bool enabled) {
  SCOPED_TRACE(feature.name);
  EXPECT_TRUE(base::internal::IsCompileOverriddenFeature(feature.name));
  EXPECT_EQ(base::FeatureList::IsEnabled(feature), enabled);

  auto* feature_list = base::FeatureList::GetInstance();
  ASSERT_NE(feature_list, nullptr);
  EXPECT_TRUE(feature_list->IsFeatureOverridden(feature.name));
  EXPECT_EQ(base::FeatureList::GetStateIfOverridden(feature), enabled);
}

}  // namespace

TEST(FeatureDefaultsTest, DisabledFeatures) {
  // Please, keep alphabetized
  const base::Feature* disabled_features[] = {
      &attribution_reporting::features::kConversionMeasurement,
      &autofill::features::kAutofillAiServerModel,
      &autofill::features::kAutofillAiWithDataSchema,
      &autofill::features::kAutofillAmbientAutofill,
      &autofill::features::kAutofillAmbientAutofillSuppression,
      &autofill::features::kAutofillEnableAmountExtraction,
      &autofill::features::kAutofillEnableBuyNowPayLater,
      &autofill::features::debug::kAutofillServerCommunication,
      &blink::features::kAllowURNsInIframes,
      &blink::features::kBackgroundResourceFetch,
      &blink::features::kFencedFrames,
      &blink::features::kPreloadingEagerViewportHeuristics,
      &blink::features::kPreloadingModerateViewportHeuristics,
      &browser_actuator::kBrowserActuator,
#if BUILDFLAG(IS_MAC)
      &browser_actuator::kBrowserActuatorLocalActuationService,
#endif
#if !BUILDFLAG(IS_ANDROID)
      &child_module::features::kDynamicPatching,
#endif
#if BUILDFLAG(ENABLE_PDF_SAVE_TO_DRIVE)
      &chrome_pdf::features::kPdfSaveToDrive,
      &chrome_pdf::features::kPdfSaveToDriveSurvey,
#endif
      &commerce::kCommerceAllowOnDemandBookmarkUpdates,
      &commerce::kCommerceMerchantViewer,
      &commerce::kPriceAnnotations,
      &commerce::kShoppingList,
      &commerce::kShoppingPDPMetrics,
      &commerce::kRetailCoupons,
      &compose::features::kComposeEligible,
      &contextual_tasks::kContextualTasks,
      &contextual_tasks::kContextualTasksCookiePrefetch,
      &contextual_tasks::kContextualTasksSidePanel,
      &critical_actions::features::kCriticalActionHistory,
#if !BUILDFLAG(IS_ANDROID)
      &default_browser::kDefaultBrowserPromptSurfaces,
      &enterprise_data_protection::kEnableForceDownloadToCloud,
      &extensions_features::kApiGlicPrivate,
#endif
#if BUILDFLAG(ENABLE_EXTENSIONS_CORE)
      &extensions_features::kApiDesktopAndroidNativeMessaging,
#endif
#if BUILDFLAG(IS_WIN) || BUILDFLAG(IS_APPLE) || BUILDFLAG(IS_LINUX)
      &feature_engagement::kIPHAutofillAccountNameEmailSuggestionFeature,
      &feature_engagement::kIPHBookmarkBarSimplifiedFeature,
      &feature_engagement::kIPHDiscardRingFeature,
      &feature_engagement::kIPHGMCCastStartStopFeature,
      &feature_engagement::kIPHPasswordsManagementBubbleAfterSaveFeature,
      &feature_engagement::kIPHPdfInkSignaturesFeature,
      &feature_engagement::kIPHReadingListInSidePanelFeature,
      &feature_engagement::kIPHSideBySidePinnableFeature,
      &feature_engagement::kIPHSideBySideTabSwitchFeature,
      &feature_engagement::kIPHSplitViewHorizontalIndirectAccessFeature,
      &feature_engagement::kIPHTabGroupsSaveV2IntroFeature,
      &feature_engagement::kIPHVerticalTabstripTutorialFeature,
#endif
      &features::kAppMenuGlowUp,
      &features::kBookmarkTriggerForPrefetch,
      &features::kChromeStructuredMetrics,
      &features::kDestroyProfileOnBrowserClose,
      &features::kDevToolsAiAssistanceContextSelectionAgent,
      &features::kDevToolsAiCodeCompletion,
      &features::kDevToolsAiCodeGeneration,
#if !BUILDFLAG(IS_ANDROID)
      &features::kDevToolsConsoleInsights,
#endif  // !BUILDFLAG(IS_ANDROID)
#if BUILDFLAG(ENABLE_DEVTOOLS_FRONTEND)
      &features::kDevToolsNewPermissionDialog,
#endif  // BUILDFLAG(ENABLE_DEVTOOLS_FRONTEND)
      &features::kDevToolsUseGcaApi,
      &features::kDigitalGoodsApi,
      &features::kEmailVerificationProtocol,
      &features::kFedCm,
      &features::kGeic,
      &features::kGlicNetworkWarmup,
      &features::kGlicTextSelectionContextMenu,
      &features::kHttpsFirstBalancedMode,
      &features::kIndigo,
#if BUILDFLAG(IS_WIN)
      &features::kLaunchOnStartup,
#endif
      &features::kNewTabPageTriggerForPrerender2,
#if BUILDFLAG(IS_WIN) || BUILDFLAG(IS_MAC)
      &features::kPdfInfoBar,
#endif
      &features::kPrefetchProxy,
      &features::kPrivacySandboxAdsAPIsOverride,
      &features::kPrivacySandboxAdsAPIsM1Override,
#if !BUILDFLAG(IS_ANDROID)
      &features::kPwaNavigationCapturing,
#endif
#if !BUILDFLAG(IS_ANDROID)
      &features::kReadAnythingOmniboxChip,
#endif
      &features::kRoundedIcons,
      &features::kSCTAuditingHashdance,
      &features::kServiceWorkerAutoPreload,
      &features::kSkillsEnabled,
      &features::kTabHoverCardImages,
      &features::kToolbarGlowUp,
#if !BUILDFLAG(IS_ANDROID)
      &features::kTrustSafetySentimentSurvey,
      &features::kTrustSafetySentimentSurveyV2,
#endif
      &features::kWebIdentityDigitalCredentials,
      &features::kWebIdentityDigitalCredentialsCreation,
      &features::kWebOTP,
#if BUILDFLAG(IS_ANDROID)
      &feed::kAndroidOpenIncognitoAsWindow,
      &feed::kFeedContainment,
      &feed::kInterestFeedV2,
#endif
      &heap_profiling::kHeapProfilerReporting,
      &history::kOrganicRepeatableQueries,
      &history_clusters::internal::kJourneysImages,
      &history_clusters::internal::kOmniboxHistoryClusterProvider,
      &lens::features::kLensOverlay,
      &lens::features::kLensOverlayOmniboxEntryPoint,
      &media::kLiveCaption,
      &metrics::features::kStructuredMetrics,
      &metrics::private_metrics::kPrivateMetricsFeature,
      &metrics::structured::kPhoneHubStructuredMetrics,
      &multistep_filter::kMultistepFilter,
      &network::features::kBrowsingTopics,
      &network::features::kCacheSharingForPervasiveResources,
      &network::features::kPervasiveSharedDictionaries,
      &network_time::kNetworkTimeServiceQuerying,
      &ntp_features::kCustomizeChromeSidePanelExtensionsCard,
      &ntp_features::kCustomizeChromeWallpaperSearch,
      &ntp_features::kNtpAlphaBackgroundCollections,
      &ntp_features::kNtpBackgroundImageErrorDetection,
      &ntp_features::kNtpCalendarModule,
      &ntp_features::kNtpChromeCartModule,
      &ntp_features::kNtpDriveModule,
      &ntp_features::kNtpDriveModuleLink,
      &ntp_tiles::kNtpMostLikelyFaviconsFromServerFeature,
      &ntp_tiles::kPopularSitesBakedInContentFeature,
      &omnibox::internal::kWebUIOmniboxPopup,
      &omnibox::internal::kWebUIOmniboxAimPopup,
      &omnibox::kAimEnabled,
      &omnibox::kAimServerEligibilitySaveCookiesEnabled,
      &omnibox::kMlUrlScoring,
#if BUILDFLAG(IS_ANDROID)
      &omnibox::kOmniboxMobileParityUpdateV2,
#endif
      &omnibox::kPlatformAgnosticXGeo,
      &omnibox::kRichAutocompletion,
      &omnibox::kStarterPackExpansion,
      &one_time_tokens::features::kGmailOtpRetrievalService,
      &optimization_guide::kPredictionModelComponentDelivery,
      &optimization_guide::features::kOptimizationGuideFetchingForSRP,
      &optimization_guide::features::kOptimizationGuideModelExecution,
      &optimization_guide::features::kOptimizationHints,
      &passage_embeddings::kPassageEmbedder,
#if !BUILDFLAG(IS_ANDROID)
      &password_change::features::kPasswordChangeWithPrivateInferenceLoginCheck,
#endif
      &password_manager::features::
          kPasswordManagerOnDeviceEncryptionMetricsReporter,
#if !BUILDFLAG(IS_ANDROID)
      &password_manager::features::kRemoteActorCredentialSharing,
      &password_manager::features::kRemoteActorCredentialSharingSearch,
#endif
      &payments::facilitated::kEnablePixAccountLinkingNative,
      &permissions::features::kCpssUseTfliteSignatureRunner,
      &permissions::features::kPermissionsPromptSurvey,
      &permissions::features::kPermissionPredictionsV2,
#if !BUILDFLAG(IS_ANDROID)
      &private_ai::kPrivateAi,
#endif  // !BUILDFLAG(IS_ANDROID)
      &private_insights::kPrivateInsightsFeature,
      &safe_browsing::kAntivirusTelemetryForDownloads,
      &safe_browsing::kClientSideDetectionClipboardCopyApi,
      &safe_browsing::kGooglePlayProtectInApkTelemetry,
      &safe_browsing::kLocalListsUseSBv5,
      &safe_browsing::kNotificationTelemetry,
#if BUILDFLAG(IS_ANDROID)
      &security_interstitials::features::kHttpsFirstDialogUi,
#endif
      &segmentation_platform::features::kAndroidTipsNotifications,
      &segmentation_platform::features::kSegmentationPlatformDeviceTier,
      &segmentation_platform::features::kSegmentationPlatformFeature,
      &segmentation_platform::features::kSegmentationPlatformTimeDelaySampling,
      &site_token_provider::features::kSiteTokenProviderEnabled,
      &stream_transport::kBrowserActuatorProtoStreamTransport,
      &subresource_filter::kAdTagging,
#if BUILDFLAG(IS_WIN) || BUILDFLAG(IS_MAC) || BUILDFLAG(IS_LINUX)
      &switches::kFirstRunDesktopRefresh,
#endif
#if !BUILDFLAG(IS_ANDROID)
      &switches::kSearchSettingsUpdate,
#endif
#if BUILDFLAG(IS_WIN) || BUILDFLAG(IS_MAC) || BUILDFLAG(IS_LINUX)
      &switches::kSearchSettingsWithMoreEngines,
#endif
      &switches::kSyncEnableBookmarksInTransportMode,
      &syncer::kSyncAutofillEntitySuppression,
      &syncer::kSyncAutofillValuableMetadata,
      &ttc::kTtc,
      &universal_optout::features::kUniversalOptOutSettings,
      &webapps::features::kWebAppsEnableMLModelForPromotion,
  };

  for (const auto* feature : disabled_features) {
    ExpectCompileOverriddenFeatureDefault(*feature, false);
  }
}

TEST(FeatureDefaultsTest, EnabledFeatures) {
  const base::Feature* enabled_features[] = {
      &omnibox::kAblateSearchProviderWarmup,
      &blink::features::kMixedContentAutoupgrade,
      &blink::features::kReducedReferrerGranularity,
      &blink::features::kUACHOverrideBlank,
      &features::kBookmarkTriggerForPrerender2KillSwitch,
      &features::kCertificateTransparencyAskBeforeEnabling,
      &features::kDesktopPWAsTabStripSettings,
#if !BUILDFLAG(IS_ANDROID)
      &features::kLocationProviderManager,
      &features::kSensorsAllowAskBlockPermissionModel,
#endif
      &media::kEnableTabMuting,
      &net::features::kPartitionConnectionsByNetworkIsolationKey,
#if BUILDFLAG(IS_IOS) || BUILDFLAG(IS_LINUX) || BUILDFLAG(IS_MAC) || \
    BUILDFLAG(IS_WIN)
      &password_manager::features::kSkipUndecryptablePasswords,
#endif
      &ntp_features::kNtpSimplificationBookmarkBar,
      &network::features::kLocalNetworkAccessChecksWebSockets,
  };

  for (const auto* feature : enabled_features) {
    ExpectCompileOverriddenFeatureDefault(*feature, true);
  }
}

TEST(FeatureDefaultsTest, DisabledBlinkRuntimeEnabledFeatures) {
  // Please, keep alphabetized.
  const base::Feature* disabled_features[] = {
      &blink::features::kAIDecisionModelAPI,
      &blink::features::kAIDecisionModelAPIForWorkers,
      &blink::features::kAIEmbeddingsAPI,
      &blink::features::kAIProofreadingAPI,
      &blink::features::kAIPromptAPI,
      &blink::features::kAIPromptAPIMultimodalInput,
      &blink::features::kAIRewriterAPI,
      &blink::features::kAISummarizationAPI,
      &blink::features::kAIWriterAPI,
      &blink::features::kControlledFrame,
      &blink::features::kExtensionScriptTagging,
      &blink::features::kFencedFramesRuntime,
      &blink::features::kGlobalPrivacyControlApi,
      &blink::features::kInstallElement,
      &blink::features::kLanguageDetectionAPI,
      &blink::features::kPrerender2,
      &blink::features::kProfilerAPI,
      &blink::features::kProfilerAPIForDedicatedWorker,
      &blink::features::kTranslationAPI,
      &blink::features::kUserMediaElement,
      &blink::features::kWebAppInstallation,
  };

  for (const auto* feature : disabled_features) {
    ExpectCompileOverriddenFeatureDefault(*feature, false);
  }
}

TEST(FeatureDefaultsTest, EnabledBlinkRuntimeEnabledFeatures) {
  // Please, keep alphabetized.
  const base::Feature* enabled_features[] = {
      &blink::features::kApproximateGeolocationPermissionAccuracyMode,
      &blink::features::kReduceUserAgentMinorVersion,
      &blink::features::kWebMCP,
  };

  for (const auto* feature : enabled_features) {
    ExpectCompileOverriddenFeatureDefault(*feature, true);
  }
}

TEST(FeatureDefaultsTest, DefaultFeatureParameters) {
#if !BUILDFLAG(IS_ANDROID)
  EXPECT_EQ(features::kLocationProviderManagerParam.default_value,
            device::mojom::LocationProviderManagerMode::kPlatformOnly);
#endif
}

// This feature flag is not exposed in a header file, so we must explicitly test
// it via its helper function
TEST(FeatureDefaultsTest, IsOmniboxEntryPointEnabled) {
  EXPECT_FALSE(lens::features::IsOmniboxEntryPointEnabled());
}
