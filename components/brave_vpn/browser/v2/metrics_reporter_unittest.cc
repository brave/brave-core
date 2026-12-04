/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/browser/v2/metrics_reporter.h"

#include <cstdint>
#include <memory>
#include <utility>

#include "base/test/metrics/histogram_tester.h"
#include "base/test/task_environment.h"
#include "base/time/time.h"
#include "brave/components/brave_vpn/browser/v2/test/fake_uptime_monitor.h"
#include "brave/components/brave_vpn/common/brave_vpn_utils.h"
#include "brave/components/brave_vpn/common/pref_names.h"
#include "brave/components/constants/pref_names.h"
#include "brave/components/time_period_storage/scoped_timezone_for_testing.h"
#include "brave/components/time_period_storage/weekly_storage.h"
#include "build/build_config.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/testing_pref_service.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace brave_vpn::v2 {

class MetricsReporterTest : public testing::Test {
 public:
  void SetUp() override {
    // MOCK_TIME starts near the Unix epoch. Move to noon of a fixed day, so
    // that tests which take minutes or hours do not cross midnight.
    base::Time start_time;
    ASSERT_TRUE(base::Time::FromString("4 Jan 2023 12:00:00", &start_time));
    task_environment_.AdvanceClock(start_time - base::Time::Now());

    brave_vpn::RegisterLocalStatePrefs(local_state_.registry());
    profile_prefs_.registry()->RegisterBooleanPref(kNewTabPageShowBraveVPN,
                                                   true);
    reporter_ = std::make_unique<MetricsReporter>(
        &local_state_, &profile_prefs_, uptime_monitor_->GetWeakPtr());
  }

  base::Time GetLastUseTime() const {
    return local_state_.GetTime(prefs::kBraveVPNLastUseTime);
  }

#if !BUILDFLAG(IS_ANDROID)
  // Connects for |duration|, then disconnects.
  void ConnectFor(base::TimeDelta duration) {
    reporter_->OnConnectionStateChanged(true);
    task_environment_.FastForwardBy(duration);
    reporter_->OnConnectionStateChanged(false);
  }

  // Returns the connected minutes persisted for the last week.
  uint64_t GetConnectedMinutes() {
    return WeeklyStorage(&local_state_,
                         prefs::kBraveVPNConnectedMinutesWeeklyStorage)
        .GetWeeklySum();
  }
#endif  // !BUILDFLAG(IS_ANDROID)

 protected:
  base::test::TaskEnvironment task_environment_{
      base::test::TaskEnvironment::TimeSource::MOCK_TIME};
  TestingPrefServiceSimple local_state_;
  TestingPrefServiceSimple profile_prefs_;
  std::unique_ptr<FakeUptimeMonitor> uptime_monitor_ =
      std::make_unique<FakeUptimeMonitor>();
  base::HistogramTester histogram_tester_;
  std::unique_ptr<MetricsReporter> reporter_;
};

TEST_F(MetricsReporterTest, NewUserReturning) {
  // Never used; recorded on construction.
  histogram_tester_.ExpectUniqueSample(kNewUserReturningHistogramName, 0, 1);

  // First use.
  reporter_->RecordAllMetrics(/*new_usage=*/true);
  histogram_tester_.ExpectBucketCount(kNewUserReturningHistogramName, 2, 1);

  // Used again on the following day.
  task_environment_.AdvanceClock(base::Days(1));
  reporter_->RecordAllMetrics(/*new_usage=*/true);
  histogram_tester_.ExpectBucketCount(kNewUserReturningHistogramName, 3, 1);

  // A week after the first use, no longer a new user.
  task_environment_.AdvanceClock(base::Days(6));
  reporter_->RecordAllMetrics(/*new_usage=*/false);
  histogram_tester_.ExpectBucketCount(kNewUserReturningHistogramName, 1, 1);

  histogram_tester_.ExpectTotalCount(kNewUserReturningHistogramName, 4);
}

TEST_F(MetricsReporterTest, DaysInMonthUsed) {
  // Not reported until the first use.
  reporter_->RecordAllMetrics(/*new_usage=*/false);
  histogram_tester_.ExpectTotalCount(kDaysInMonthUsedHistogramName, 0);

  // Several uses within a day count as one day.
  reporter_->RecordAllMetrics(/*new_usage=*/true);
  reporter_->RecordAllMetrics(/*new_usage=*/true);
  histogram_tester_.ExpectUniqueSample(kDaysInMonthUsedHistogramName, 1, 2);

  task_environment_.AdvanceClock(base::Days(1));
  reporter_->RecordAllMetrics(/*new_usage=*/true);
  histogram_tester_.ExpectBucketCount(kDaysInMonthUsedHistogramName, 2, 1);

  // Both days are more than a month ago.
  task_environment_.AdvanceClock(base::Days(30));
  reporter_->RecordAllMetrics(/*new_usage=*/false);
  histogram_tester_.ExpectBucketCount(kDaysInMonthUsedHistogramName, 0, 1);
}

TEST_F(MetricsReporterTest, LastUsageTime) {
  // Not reported until the first use.
  histogram_tester_.ExpectTotalCount(kLastUsageTimeHistogramName, 0);

  reporter_->RecordAllMetrics(/*new_usage=*/true);
  histogram_tester_.ExpectUniqueSample(kLastUsageTimeHistogramName, 1, 1);

  // Used again: the last use is recent, however long ago the first one was.
  task_environment_.AdvanceClock(base::Days(10));
  reporter_->RecordAllMetrics(/*new_usage=*/true);
  histogram_tester_.ExpectUniqueSample(kLastUsageTimeHistogramName, 1, 2);

  // Not used for more than a week.
  task_environment_.AdvanceClock(base::Days(10));
  reporter_->RecordAllMetrics(/*new_usage=*/false);
  histogram_tester_.ExpectBucketCount(kLastUsageTimeHistogramName, 2, 1);
}

// The widget is also shown as a promo to users who have not purchased the VPN,
// so usage must be recorded in the initial, not purchased, state.
TEST_F(MetricsReporterTest, WidgetUsage) {
  // Not reported until the first use.
  reporter_->RecordWidgetUsage(/*new_usage=*/false);
  histogram_tester_.ExpectTotalCount(kWidgetUsageHistogramName, 0);

  // The buckets are: one use, up to 10, up to 20, and more than 20.
  for (int i = 0; i < 21; ++i) {
    reporter_->RecordWidgetUsage(/*new_usage=*/true);
  }
  histogram_tester_.ExpectBucketCount(kWidgetUsageHistogramName, 0, 1);
  histogram_tester_.ExpectBucketCount(kWidgetUsageHistogramName, 1, 9);
  histogram_tester_.ExpectBucketCount(kWidgetUsageHistogramName, 2, 10);
  histogram_tester_.ExpectBucketCount(kWidgetUsageHistogramName, 3, 1);

  // Reported along with the other metrics.
  reporter_->RecordAllMetrics(/*new_usage=*/false);
  histogram_tester_.ExpectBucketCount(kWidgetUsageHistogramName, 3, 2);

  // Usage older than a week is not reported.
  task_environment_.AdvanceClock(base::Days(7));
  reporter_->RecordAllMetrics(/*new_usage=*/false);
  histogram_tester_.ExpectTotalCount(kWidgetUsageHistogramName, 22);
}

TEST_F(MetricsReporterTest, HideWidget) {
  histogram_tester_.ExpectTotalCount(kHideWidgetHistogramName, 0);

  profile_prefs_.SetBoolean(kNewTabPageShowBraveVPN, false);
  histogram_tester_.ExpectUniqueSample(kHideWidgetHistogramName, true, 1);

  // Showing the widget again is not reported.
  profile_prefs_.SetBoolean(kNewTabPageShowBraveVPN, true);
  histogram_tester_.ExpectTotalCount(kHideWidgetHistogramName, 1);
}

TEST_F(MetricsReporterTest, ReportsDaily) {
  histogram_tester_.ExpectTotalCount(kNewUserReturningHistogramName, 1);

  task_environment_.FastForwardBy(base::Hours(23));
  histogram_tester_.ExpectTotalCount(kNewUserReturningHistogramName, 1);
  task_environment_.FastForwardBy(base::Hours(1));
  histogram_tester_.ExpectTotalCount(kNewUserReturningHistogramName, 2);
  task_environment_.FastForwardBy(base::Hours(24));
  histogram_tester_.ExpectTotalCount(kNewUserReturningHistogramName, 3);

  // A report in between restarts the 24-hour interval.
  task_environment_.FastForwardBy(base::Hours(12));
  reporter_->RecordAllMetrics(/*new_usage=*/false);
  histogram_tester_.ExpectTotalCount(kNewUserReturningHistogramName, 4);
  task_environment_.FastForwardBy(base::Hours(23));
  histogram_tester_.ExpectTotalCount(kNewUserReturningHistogramName, 4);
  task_environment_.FastForwardBy(base::Hours(1));
  histogram_tester_.ExpectTotalCount(kNewUserReturningHistogramName, 5);

  // None of these reports count as usage.
  EXPECT_TRUE(GetLastUseTime().is_null());
}

#if !BUILDFLAG(IS_ANDROID)

TEST_F(MetricsReporterTest, ConnectingCountsAsUsage) {
  // Repeats the initial state.
  reporter_->OnConnectionStateChanged(false);
  histogram_tester_.ExpectUniqueSample(kNewUserReturningHistogramName, 0, 1);
  EXPECT_TRUE(GetLastUseTime().is_null());

  reporter_->OnConnectionStateChanged(true);
  histogram_tester_.ExpectBucketCount(kNewUserReturningHistogramName, 2, 1);
  EXPECT_EQ(GetLastUseTime(), base::Time::Now().LocalMidnight());

  // Neither repeating the current state nor disconnecting is a new usage.
  reporter_->OnConnectionStateChanged(true);
  reporter_->OnConnectionStateChanged(false);
  histogram_tester_.ExpectTotalCount(kNewUserReturningHistogramName, 2);
}

TEST_F(MetricsReporterTest, ConnectedDuration) {
  // Not reported until purchased.
  task_environment_.FastForwardBy(base::Minutes(5));
  histogram_tester_.ExpectTotalCount(kConnectedDurationHistogramName, 0);

  // Reported once purchased, but not sampled while disconnected.
  reporter_->OnPurchasedStateChanged(true);
  task_environment_.FastForwardBy(base::Minutes(5));
  histogram_tester_.ExpectUniqueSample(kConnectedDurationHistogramName, 0, 1);

  // Reported every minute while connected: 1% to 4% of the browser usage time.
  reporter_->OnConnectionStateChanged(true);
  task_environment_.FastForwardBy(base::Minutes(4));
  histogram_tester_.ExpectBucketCount(kConnectedDurationHistogramName, 2, 4);
  EXPECT_EQ(GetConnectedMinutes(), 4u);

  // Reported on disconnection, and not sampled after that.
  reporter_->OnConnectionStateChanged(false);
  histogram_tester_.ExpectBucketCount(kConnectedDurationHistogramName, 2, 5);
  task_environment_.FastForwardBy(base::Minutes(30));
  histogram_tester_.ExpectBucketCount(kConnectedDurationHistogramName, 2, 5);
  EXPECT_EQ(GetConnectedMinutes(), 4u);

  // Reported daily while disconnected.
  task_environment_.FastForwardBy(base::Hours(24));
  histogram_tester_.ExpectBucketCount(kConnectedDurationHistogramName, 2, 6);
}

TEST_F(MetricsReporterTest, ConnectedDurationBuckets) {
  reporter_->OnPurchasedStateChanged(true);
  ConnectFor(base::Minutes(33));
  ASSERT_EQ(GetConnectedMinutes(), 33u);

  constexpr struct {
    base::TimeDelta used_time;
    int expected_bucket;
  } kTestCases[] = {
      {base::Minutes(40000), 0},  // Less than 0.1%, rounded down to 0.
      {base::Minutes(6600), 1},   // 0.5%
      {base::Minutes(660), 2},    // 5%
      {base::Minutes(100), 3},    // 33%
      {base::Minutes(99), 4},     // 33.3%
  };
  for (const auto& test_case : kTestCases) {
    SCOPED_TRACE(test_case.expected_bucket);
    uptime_monitor_->set_used_time_in_week(test_case.used_time);
    base::HistogramTester histogram_tester;
    reporter_->RecordAllMetrics(/*new_usage=*/false);
    histogram_tester.ExpectUniqueSample(kConnectedDurationHistogramName,
                                        test_case.expected_bucket, 1);
  }
}

TEST_F(MetricsReporterTest, ConnectedTimeRequiresPurchase) {
  reporter_->OnConnectionStateChanged(true);
  task_environment_.FastForwardBy(base::Minutes(5));
  EXPECT_EQ(GetConnectedMinutes(), 0u);

  // Only the time since the purchase counts.
  reporter_->OnPurchasedStateChanged(true);
  task_environment_.FastForwardBy(base::Minutes(3));
  EXPECT_EQ(GetConnectedMinutes(), 3u);

  reporter_->OnPurchasedStateChanged(false);
  task_environment_.FastForwardBy(base::Minutes(5));
  EXPECT_EQ(GetConnectedMinutes(), 3u);
}

TEST_F(MetricsReporterTest, PartialMinutesCarryOver) {
  reporter_->OnPurchasedStateChanged(true);

  ConnectFor(base::Seconds(150));
  EXPECT_EQ(GetConnectedMinutes(), 2u);

  // The time between connections does not count.
  task_environment_.FastForwardBy(base::Minutes(10));
  ConnectFor(base::Seconds(20));
  EXPECT_EQ(GetConnectedMinutes(), 2u);

  ConnectFor(base::Seconds(10));
  EXPECT_EQ(GetConnectedMinutes(), 3u);
}

// A repeated notification, such as a state resync, must not restart the
// sampling interval.
TEST_F(MetricsReporterTest, RepeatedStateDoesNotAffectConnectedTime) {
  reporter_->OnPurchasedStateChanged(true);
  reporter_->OnConnectionStateChanged(true);

  task_environment_.FastForwardBy(base::Seconds(40));
  reporter_->OnPurchasedStateChanged(true);
  reporter_->OnConnectionStateChanged(true);
  task_environment_.FastForwardBy(base::Seconds(20));
  EXPECT_EQ(GetConnectedMinutes(), 1u);
}

TEST_F(MetricsReporterTest, ConnectedTimeRequiresBrowserInUse) {
  uptime_monitor_->set_is_in_use(false);
  reporter_->OnPurchasedStateChanged(true);
  reporter_->OnConnectionStateChanged(true);
  task_environment_.FastForwardBy(base::Minutes(5));
  EXPECT_EQ(GetConnectedMinutes(), 0u);

  // Once in use again, only the time since the last idle sample counts.
  uptime_monitor_->set_is_in_use(true);
  task_environment_.FastForwardBy(base::Seconds(30));
  reporter_->OnConnectionStateChanged(false);
  EXPECT_EQ(GetConnectedMinutes(), 0u);

  ConnectFor(base::Seconds(30));
  EXPECT_EQ(GetConnectedMinutes(), 1u);
}

TEST_F(MetricsReporterTest, SystemSleepIsNotConnectedTime) {
  reporter_->OnPurchasedStateChanged(true);
  reporter_->OnConnectionStateChanged(true);
  task_environment_.FastForwardBy(base::Minutes(1));
  EXPECT_EQ(GetConnectedMinutes(), 1u);

  // On some platforms base::TimeTicks advances during sleep, so the next sample
  // comes hours after the previous one. It counts as a single interval.
  task_environment_.SuspendedAdvanceClock(base::Hours(8));
  reporter_->OnConnectionStateChanged(false);
  EXPECT_EQ(GetConnectedMinutes(), 2u);
}

TEST_F(MetricsReporterTest, NoConnectedDurationWithoutBrowserUsageTime) {
  uptime_monitor_->set_used_time_in_week(base::TimeDelta());
  reporter_->OnPurchasedStateChanged(true);
  ConnectFor(base::Minutes(5));
  histogram_tester_.ExpectTotalCount(kConnectedDurationHistogramName, 0);
}

TEST_F(MetricsReporterTest, UptimeMonitorDestroyedWhileConnected) {
  reporter_->OnPurchasedStateChanged(true);
  reporter_->OnConnectionStateChanged(true);
  task_environment_.FastForwardBy(base::Minutes(2));

  uptime_monitor_.reset();
  base::HistogramTester histogram_tester;
  task_environment_.FastForwardBy(base::Minutes(5));
  reporter_->OnConnectionStateChanged(false);
  EXPECT_EQ(GetConnectedMinutes(), 2u);
  histogram_tester.ExpectTotalCount(kConnectedDurationHistogramName, 0);
}

#else  // !BUILDFLAG(IS_ANDROID)

TEST_F(MetricsReporterTest, InvalidBackgroundSessionIsNotUsage) {
  const int64_t now = base::Time::Now().InMillisecondsSinceUnixEpoch();
  const std::pair<int64_t, int64_t> kTestCases[] = {
      {-1, -1},        // No session since the last report.
      {now, -1},       // The session is still running.
      {-1, now},       // No start time.
      {now, now - 1},  // Ends before it starts.
  };
  for (const auto& [start_time_ms, end_time_ms] : kTestCases) {
    SCOPED_TRACE(testing::Message() << start_time_ms << " - " << end_time_ms);
    base::HistogramTester histogram_tester;
    reporter_->RecordAndroidBackgroundP3A(start_time_ms, end_time_ms);
    // The existing metrics are still refreshed.
    histogram_tester.ExpectUniqueSample(kNewUserReturningHistogramName, 0, 1);
    histogram_tester.ExpectTotalCount(kDaysInMonthUsedHistogramName, 0);
    EXPECT_TRUE(GetLastUseTime().is_null());
  }
}

// Sessions from noon to noon two days later, across a 23-hour spring-forward
// day and a 25-hour fall-back day in New York.
class MetricsReporterDstTest
    : public MetricsReporterTest,
      public testing::WithParamInterface<std::pair<const char*, const char*>> {
};

TEST_P(MetricsReporterDstTest, BackgroundSessionCountsEachDayOnce) {
  ScopedTimezoneForTesting scoped_timezone("America/New_York");
  base::Time session_start;
  base::Time session_end;
  ASSERT_TRUE(base::Time::FromString(GetParam().first, &session_start));
  ASSERT_TRUE(base::Time::FromString(GetParam().second, &session_end));
  task_environment_.AdvanceClock(session_end - base::Time::Now());
  base::HistogramTester histogram_tester;

  reporter_->RecordAndroidBackgroundP3A(
      session_start.InMillisecondsSinceUnixEpoch(),
      session_end.InMillisecondsSinceUnixEpoch());

  EXPECT_EQ(GetLastUseTime(), session_end.LocalMidnight());
  // Each metric is reported once, for the whole session: a new user who
  // returned on the following day, used on three days, last used this week.
  histogram_tester.ExpectUniqueSample(kNewUserReturningHistogramName, 3, 1);
  histogram_tester.ExpectUniqueSample(kDaysInMonthUsedHistogramName, 3, 1);
  histogram_tester.ExpectUniqueSample(kLastUsageTimeHistogramName, 1, 1);
}

INSTANTIATE_TEST_SUITE_P(
    ,
    MetricsReporterDstTest,
    testing::Values(std::pair{"7 Mar 2026 12:00:00", "9 Mar 2026 12:00:00"},
                    std::pair{"31 Oct 2026 12:00:00", "2 Nov 2026 12:00:00"}));

#endif  // !BUILDFLAG(IS_ANDROID)

}  // namespace brave_vpn::v2
