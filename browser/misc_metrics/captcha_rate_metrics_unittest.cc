/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/misc_metrics/captcha_rate_metrics.h"

#include <memory>

#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/test/metrics/histogram_tester.h"
#include "base/time/time.h"
#include "base/values.h"
#include "brave/browser/brave_shields/brave_shields_settings_service_factory.h"
#include "brave/browser/misc_metrics/captcha_metrics_test_utils.h"
#include "brave/components/brave_shields/core/browser/brave_shields_settings_service.h"
#include "brave/components/brave_shields/core/common/shields_settings.mojom.h"
#include "brave/components/brave_vpn/common/buildflags/buildflags.h"
#include "brave/components/misc_metrics/pref_names.h"
#include "build/build_config.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/test/base/testing_profile.h"
#include "components/keyed_service/core/keyed_service.h"
#include "components/prefs/testing_pref_service.h"
#include "content/public/browser/browser_context.h"
#include "content/public/test/browser_task_environment.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

#if BUILDFLAG(ENABLE_BRAVE_VPN)
#include "brave/browser/brave_vpn/brave_vpn_service_factory.h"
#include "brave/components/brave_vpn/browser/test/fake_brave_vpn_service.h"
#endif  // BUILDFLAG(ENABLE_BRAVE_VPN)

namespace misc_metrics {

class CaptchaInteractiveRateMetricsTest
    : public testing::TestWithParam<CaptchaInteractiveRateConfig> {
 public:
  CaptchaInteractiveRateMetricsTest()
      : task_environment_(base::test::TaskEnvironment::TimeSource::MOCK_TIME) {
    BraveShieldsSettingsServiceFactory::GetInstance();
#if BUILDFLAG(ENABLE_BRAVE_VPN)
    brave_vpn::BraveVpnServiceFactory::GetInstance();
#endif  // BUILDFLAG(ENABLE_BRAVE_VPN)
  }

  void SetUp() override {
    CaptchaRateMetrics::RegisterPrefs(pref_service_.registry());

    TestingProfile::Builder builder;
#if BUILDFLAG(ENABLE_BRAVE_VPN) && !BUILDFLAG(IS_ANDROID)
    builder.AddTestingFactory(
        brave_vpn::BraveVpnServiceFactory::GetInstance(),
        base::BindRepeating(
            [](content::BrowserContext*) -> std::unique_ptr<KeyedService> {
              return std::make_unique<TestVpnService>();
            }));
#endif  // BUILDFLAG(ENABLE_BRAVE_VPN) && !BUILDFLAG(IS_ANDROID)
    profile_ = builder.Build();
    active_profile_ = profile_.get();

    metrics_ = std::make_unique<CaptchaRateMetrics>(
        &pref_service_, BraveShieldsSettingsServiceFactory::GetInstance());
    // Construction sets last-report time without emitting. Advance so later
    // records stay inside the reporting window.
    task_environment_.FastForwardBy(base::Seconds(1));
  }

  void RecordPageLoad(Profile* profile = nullptr) {
    Profile* target = profile ? profile : active_profile_.get();
    metrics_->RecordPageLoad(target, kCaptchaRateTestUrl);
  }

  void RecordUserActivatedCaptcha(Profile* profile = nullptr) {
    Profile* target = profile ? profile : active_profile_.get();
    metrics_->RecordUserActivatedCaptcha(target, kCaptchaRateTestUrl);
  }

  bool MatchesConfiguration(Profile* profile) {
    return MatchesConfiguration(profile, kCaptchaRateTestUrl);
  }

  bool MatchesConfiguration(Profile* profile, const GURL& url) {
    return metrics_->GetInteractiveRateConfig(profile, url) == GetParam();
  }

  const char* HistogramName() {
    return CaptchaInteractiveRateHistogramName(GetParam());
  }

  const base::DictValue* RecordedCounts() {
    return GetCaptchaInteractiveRateCounts(pref_service_, GetParam());
  }

  // Loads the parameterized config. |configuration_bits| uses 0 for the
  // config's required value and 1 for a deviation from that value.
  Profile* LoadConfiguration(int configuration_bits = 0) {
    Profile* profile = LoadCaptchaInteractiveRateTestConfiguration(
        profile_.get(), GetParam(), configuration_bits);
#if BUILDFLAG(ENABLE_BRAVE_VPN) && !BUILDFLAG(IS_ANDROID)
    vpn_service()->set_connected(configuration_bits & kCaptchaConfigVpnBit);
#endif  // BUILDFLAG(ENABLE_BRAVE_VPN) && !BUILDFLAG(IS_ANDROID)
    active_profile_ = profile;
    return profile;
  }

  brave_shields::BraveShieldsSettingsService* shields_settings() {
    return BraveShieldsSettingsServiceFactory::GetForProfile(profile_.get());
  }

 protected:
#if BUILDFLAG(ENABLE_BRAVE_VPN) && !BUILDFLAG(IS_ANDROID)
  class TestVpnService : public brave_vpn::FakeBraveVpnService {
   public:
    bool IsConnected() const override { return connected_; }
    void set_connected(bool connected) { connected_ = connected; }

   private:
    bool connected_ = false;
  };

  TestVpnService* vpn_service() {
    return static_cast<TestVpnService*>(
        brave_vpn::BraveVpnServiceFactory::GetForProfile(profile_.get()));
  }
#endif  // BUILDFLAG(ENABLE_BRAVE_VPN) && !BUILDFLAG(IS_ANDROID)

  const GURL kCaptchaRateTestUrl{"https://example.com"};
  const GURL kCaptchaRateOtherUrl{"https://other.example"};

  content::BrowserTaskEnvironment task_environment_;
  TestingPrefServiceSimple pref_service_;
  std::unique_ptr<TestingProfile> profile_;
  raw_ptr<Profile> active_profile_ = nullptr;
  std::unique_ptr<CaptchaRateMetrics> metrics_;
  base::HistogramTester histogram_tester_;
};

TEST_P(CaptchaInteractiveRateMetricsTest,
       NullProfileDoesNotMatchConfiguration) {
  EXPECT_FALSE(MatchesConfiguration(nullptr));
}

TEST_P(CaptchaInteractiveRateMetricsTest,
       PerSiteShieldsOverrideDoesNotMatchConfiguration) {
  LoadConfiguration();
  EXPECT_TRUE(MatchesConfiguration(profile_.get()));

  shields_settings()->SetFingerprintMode(
      brave_shields::mojom::FingerprintMode::ALLOW_MODE, kCaptchaRateTestUrl);
  EXPECT_FALSE(MatchesConfiguration(profile_.get()));
  EXPECT_TRUE(MatchesConfiguration(profile_.get(), kCaptchaRateOtherUrl));

  LoadConfiguration();
  shields_settings()->SetFingerprintMode(
      brave_shields::mojom::FingerprintMode::STANDARD_MODE,
      kCaptchaRateTestUrl);
  shields_settings()->SetAdBlockMode(brave_shields::mojom::AdBlockMode::ALLOW,
                                     kCaptchaRateTestUrl);
  EXPECT_FALSE(MatchesConfiguration(profile_.get()));
  EXPECT_TRUE(MatchesConfiguration(profile_.get(), kCaptchaRateOtherUrl));

  LoadConfiguration();
  shields_settings()->SetFingerprintMode(
      brave_shields::mojom::FingerprintMode::STANDARD_MODE,
      kCaptchaRateTestUrl);
  shields_settings()->SetAdBlockMode(
      brave_shields::mojom::AdBlockMode::STANDARD, kCaptchaRateTestUrl);
  shields_settings()->SetBraveShieldsEnabled(false, kCaptchaRateTestUrl);
  EXPECT_FALSE(MatchesConfiguration(profile_.get()));
  EXPECT_TRUE(MatchesConfiguration(profile_.get(), kCaptchaRateOtherUrl));
}

TEST_P(CaptchaInteractiveRateMetricsTest, ConfigurationBits) {
  for (int configuration = 0; configuration < (1 << 4); ++configuration) {
    SCOPED_TRACE(configuration);

    // Reset original Shields so incognito deviations start from baseline.
    LoadConfiguration();
    Profile* profile = LoadConfiguration(configuration);
    ASSERT_TRUE(profile);

    brave_shields::BraveShieldsSettingsService* matching_shields =
        BraveShieldsSettingsServiceFactory::GetForProfile(profile);
    ASSERT_TRUE(matching_shields);
    EXPECT_EQ(matching_shields->GetDefaultFingerprintMode(),
              (configuration & kCaptchaConfigFingerprintBit)
                  ? brave_shields::mojom::FingerprintMode::ALLOW_MODE
                  : brave_shields::mojom::FingerprintMode::STANDARD_MODE);
    EXPECT_EQ(matching_shields->GetDefaultAdBlockMode(),
              (configuration & kCaptchaConfigAdBlockBit)
                  ? brave_shields::mojom::AdBlockMode::ALLOW
                  : brave_shields::mojom::AdBlockMode::STANDARD);
    if (configuration & kCaptchaConfigIncognitoBit) {
      EXPECT_EQ(shields_settings()->GetDefaultFingerprintMode(),
                brave_shields::mojom::FingerprintMode::STANDARD_MODE);
      EXPECT_EQ(shields_settings()->GetDefaultAdBlockMode(),
                brave_shields::mojom::AdBlockMode::STANDARD);
    }

    const bool matches = MatchesConfiguration(profile);

    int required_bits = configuration;
#if !BUILDFLAG(ENABLE_BRAVE_VPN) || BUILDFLAG(IS_ANDROID)
    // VPN connection state is not part of the configuration on this platform.
    required_bits &= ~kCaptchaConfigVpnBit;
#endif  // !BUILDFLAG(ENABLE_BRAVE_VPN) || BUILDFLAG(IS_ANDROID)
    EXPECT_EQ(matches, required_bits == 0);
  }

  LoadConfiguration();
  shields_settings()->SetDefaultAdBlockMode(
      brave_shields::mojom::AdBlockMode::AGGRESSIVE);
  EXPECT_FALSE(MatchesConfiguration(profile_.get()));
}

TEST_P(CaptchaInteractiveRateMetricsTest, RecordsPageLoadsAndUserActivated) {
  LoadConfiguration();
  RecordPageLoad();
  RecordPageLoad();
  RecordUserActivatedCaptcha();

  const base::DictValue* counts = RecordedCounts();
  ASSERT_TRUE(counts);
  EXPECT_EQ(counts->FindInt(kCaptchaInteractiveRateDictValuePageLoadKey), 2);
  EXPECT_EQ(counts->FindInt(kCaptchaInteractiveRateDictValueUserActivatedKey),
            1);
}

TEST_P(CaptchaInteractiveRateMetricsTest,
       DoesNotRecordInteractiveRateWhenConfigurationDoesNotMatch) {
  LoadConfiguration(kCaptchaConfigIncognitoBit);
  RecordPageLoad();
  RecordUserActivatedCaptcha();

  LoadConfiguration(kCaptchaConfigFingerprintBit);
  RecordPageLoad();
  RecordUserActivatedCaptcha();

  LoadConfiguration();
  shields_settings()->SetBraveShieldsEnabled(false, kCaptchaRateTestUrl);
  RecordPageLoad();
  RecordUserActivatedCaptcha();

  EXPECT_FALSE(RecordedCounts());
}

TEST_P(CaptchaInteractiveRateMetricsTest,
       DoesNotReportInteractiveRateUntilInterval) {
  LoadConfiguration();
  RecordPageLoad();
  RecordUserActivatedCaptcha();
  task_environment_.FastForwardBy(base::Days(6));

  histogram_tester_.ExpectTotalCount(HistogramName(), 0);
}

TEST_P(CaptchaInteractiveRateMetricsTest, ReportsInteractiveRateAfterWeek) {
  LoadConfiguration();
  for (int i = 0; i < 100; ++i) {
    RecordPageLoad();
  }
  for (int i = 0; i < 5; ++i) {
    RecordUserActivatedCaptcha();
  }

  task_environment_.FastForwardBy(base::Days(7));

  // 5/100 = 5% -> bucket index for upper bound 5 in {0,1,2,5,10,25,50}.
  histogram_tester_.ExpectUniqueSample(HistogramName(), 3, 1);
}

TEST_P(CaptchaInteractiveRateMetricsTest,
       ReportsZeroInteractiveRateWithPageLoadsOnly) {
  LoadConfiguration();
  RecordPageLoad();
  task_environment_.FastForwardBy(base::Days(7));

  histogram_tester_.ExpectUniqueSample(HistogramName(), 0, 1);
}

TEST_P(CaptchaInteractiveRateMetricsTest,
       DoesNotReportInteractiveRateWithoutPageLoads) {
  LoadConfiguration();
  RecordUserActivatedCaptcha();
  task_environment_.FastForwardBy(base::Days(7));

  histogram_tester_.ExpectTotalCount(HistogramName(), 0);
}

TEST_P(CaptchaInteractiveRateMetricsTest,
       ClearsInteractiveRateCountsAfterReport) {
  LoadConfiguration();
  RecordPageLoad();
  RecordUserActivatedCaptcha();
  task_environment_.FastForwardBy(base::Days(7));
  histogram_tester_.ExpectTotalCount(HistogramName(), 1);

  EXPECT_TRUE(
      pref_service_.GetDict(kMiscMetricsCaptchaRatesDictionaryPref).empty());

  // Next week with no new activity should not emit.
  task_environment_.FastForwardBy(base::Days(7));
  histogram_tester_.ExpectTotalCount(HistogramName(), 1);
}

INSTANTIATE_TEST_SUITE_P(
    ,
    CaptchaInteractiveRateMetricsTest,
    testing::Values(CaptchaInteractiveRateConfig::kBaseline),
    [](const testing::TestParamInfo<CaptchaInteractiveRateConfig>& info) {
      return CaptchaInteractiveRateTestConfigName(info.param);
    });

}  // namespace misc_metrics
