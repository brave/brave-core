/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/misc_metrics/captcha/internal/captcha_interactive_rate_metrics.h"

#include <memory>

#include "base/test/metrics/histogram_tester.h"
#include "base/time/time.h"
#include "brave/browser/misc_metrics/captcha/internal/captcha_detection_service.h"
#include "brave/components/misc_metrics/pref_names.h"
#include "components/prefs/testing_pref_service.h"
#include "content/public/test/browser_task_environment.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace misc_metrics {

class CaptchaInteractiveRateMetricsTest : public testing::Test {
 public:
  CaptchaInteractiveRateMetricsTest()
      : task_environment_(base::test::TaskEnvironment::TimeSource::MOCK_TIME) {}

  void SetUp() override {
    CaptchaInteractiveRateMetrics::RegisterPrefs(pref_service_.registry());
    detection_service_ = std::make_unique<CaptchaDetectionService>();
    metrics_ = std::make_unique<CaptchaInteractiveRateMetrics>(
        &pref_service_, detection_service_.get());
    task_environment_.FastForwardBy(base::Seconds(1));
  }

  void RecordPageLoad() {
    metrics_->MaybeRecordForConfig("baseline", /*increment_page_load=*/true,
                                   /*increment_user_activated=*/false);
  }

  void RecordUserActivated() {
    metrics_->MaybeRecordForConfig("baseline", /*increment_page_load=*/false,
                                   /*increment_user_activated=*/true);
  }

 protected:
  content::BrowserTaskEnvironment task_environment_;
  TestingPrefServiceSimple pref_service_;
  std::unique_ptr<CaptchaDetectionService> detection_service_;
  std::unique_ptr<CaptchaInteractiveRateMetrics> metrics_;
  base::HistogramTester histogram_tester_;
};

TEST_F(CaptchaInteractiveRateMetricsTest, DoesNotReportOnConstruction) {
  histogram_tester_.ExpectTotalCount(
      kCaptchaInteractiveRateBaselineHistogramName, 0);
}

TEST_F(CaptchaInteractiveRateMetricsTest, DoesNotReportUntilInterval) {
  RecordPageLoad();
  RecordUserActivated();
  task_environment_.FastForwardBy(base::Days(6));

  histogram_tester_.ExpectTotalCount(
      kCaptchaInteractiveRateBaselineHistogramName, 0);
}

TEST_F(CaptchaInteractiveRateMetricsTest, ReportsPercentageAfterWeek) {
  for (int i = 0; i < 100; ++i) {
    RecordPageLoad();
  }
  for (int i = 0; i < 5; ++i) {
    RecordUserActivated();
  }

  task_environment_.FastForwardBy(base::Days(7));

  // 5/100 = 5% → bucket index for upper bound 5 in {0,1,2,5,10,25,50}.
  histogram_tester_.ExpectUniqueSample(
      kCaptchaInteractiveRateBaselineHistogramName, 3, 1);
}

TEST_F(CaptchaInteractiveRateMetricsTest, ReportsZeroPercentWithPageLoadsOnly) {
  RecordPageLoad();
  task_environment_.FastForwardBy(base::Days(7));

  histogram_tester_.ExpectUniqueSample(
      kCaptchaInteractiveRateBaselineHistogramName, 0, 1);
}

TEST_F(CaptchaInteractiveRateMetricsTest, DoesNotReportWithoutPageLoads) {
  RecordUserActivated();
  task_environment_.FastForwardBy(base::Days(7));

  histogram_tester_.ExpectTotalCount(
      kCaptchaInteractiveRateBaselineHistogramName, 0);
}

TEST_F(CaptchaInteractiveRateMetricsTest, ClearsCountsAfterReport) {
  RecordPageLoad();
  RecordUserActivated();
  task_environment_.FastForwardBy(base::Days(7));
  histogram_tester_.ExpectTotalCount(
      kCaptchaInteractiveRateBaselineHistogramName, 1);

  EXPECT_TRUE(pref_service_.GetDict(kCaptchaRatesDictPref).empty());

  // Next week with no new activity should not emit.
  task_environment_.FastForwardBy(base::Days(7));
  histogram_tester_.ExpectTotalCount(
      kCaptchaInteractiveRateBaselineHistogramName, 1);
}

}  // namespace misc_metrics
