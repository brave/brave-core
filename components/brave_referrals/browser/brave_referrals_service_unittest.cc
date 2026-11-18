// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/brave_referrals/browser/brave_referrals_service.h"

#include <memory>
#include <string>
#include <utility>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/notreached.h"
#include "base/strings/string_number_conversions.h"
#include "base/test/bind.h"
#include "base/test/values_test_util.h"
#include "base/time/time.h"
#include "brave/components/brave_referrals/common/pref_names.h"
#include "brave/components/constants/network_constants.h"
#include "brave/components/constants/pref_names.h"
#include "build/blink_buildflags.h"
#include "build/build_config.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/testing_pref_service.h"
#include "services/network/public/cpp/data_element.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/weak_wrapper_shared_url_loader_factory.h"
#include "services/network/test/test_url_loader_factory.h"
#include "testing/gtest/include/gtest/gtest.h"

#if BUILDFLAG(USE_BLINK)
#include "content/public/test/browser_task_environment.h"
#else
#include "ios/web/public/test/web_task_environment.h"
#endif  // BUILDFLAG(USE_BLINK)

namespace brave {

namespace {

constexpr char kTestPromoCode[] = "TEST123";
constexpr char kTestDownloadId[] = "test-download-id";

}  // namespace

class BraveReferralsServiceTest : public testing::Test {
 public:
  BraveReferralsServiceTest()
      : task_environment_(base::test::TaskEnvironment::TimeSource::MOCK_TIME),
        shared_url_loader_factory_(
            base::MakeRefCounted<network::WeakWrapperSharedURLLoaderFactory>(
                &url_loader_factory_)) {}

  void SetUp() override {
    ASSERT_TRUE(temp_dir_.CreateUniqueTempDir());

    // Set up environment for testing
    RegisterPrefsForBraveReferralsService(pref_service_.registry());
    pref_service_.registry()->RegisterBooleanPref(kStatsReportingEnabled, true);

#if !BUILDFLAG(IS_IOS)
    // Create a test promo code file
    auto promo_code_file_path = temp_dir_.GetPath().AppendASCII("promoCode");
    ASSERT_TRUE(base::WriteFile(promo_code_file_path, kTestPromoCode));
    BraveReferralsService::SetPromoFilePathForTesting(promo_code_file_path);
#endif

    // Set up URL loader factory interceptor
    url_loader_factory_.SetInterceptor(base::BindLambdaForTesting(
        [&](const network::ResourceRequest& request) {
          std::string response_body;
          if (request.url.path().starts_with("/promo/initialize")) {
            // Respond with a successful init response
            response_body =
                "{\"download_id\":\"" + std::string(kTestDownloadId) + "\"}";
          } else if (request.url.path() == "/promo/activity") {
            // Respond with a successful finalization check response
            response_body = "{\"finalized\":true}";
          } else if (request.url.path() == kBraveConversionPath) {
            // Respond with an empty body.
            conversion_request_count_++;
            conversion_request_body_ =
                std::string(request.request_body->elements()
                                ->at(0)
                                .As<network::DataElementBytes>()
                                .AsStringPiece());
          } else {
            ADD_FAILURE() << "Unhandled request: " << request.url.spec();
          }

          url_loader_factory_.AddResponse(request.url.spec(), response_body);
          request_count_++;
        }));

    referral_initialized_callback_ =
        base::BindLambdaForTesting([&](const std::string& download_id) {
          init_callback_called_ = true;
          received_download_id_ = download_id;
        });
    BraveReferralsService::SetReferralInitializedCallbackForTesting(
        &referral_initialized_callback_);
  }

  void TearDown() override {
    referrals_service_.reset();
#if !BUILDFLAG(IS_IOS)
    BraveReferralsService::SetPromoFilePathForTesting(base::FilePath());
#endif
    BraveReferralsService::SetReferralInitializedCallbackForTesting(nullptr);
  }

  class TestBraveReferralsServiceDelegate
      : public BraveReferralsService::Delegate {
   public:
    TestBraveReferralsServiceDelegate() = default;
    ~TestBraveReferralsServiceDelegate() override = default;

    void OnInitialized() override {}

#if !BUILDFLAG(IS_IOS)
    base::FilePath GetUserDataDirectory() override { return user_data_dir_; }
#endif

    network::mojom::URLLoaderFactory* GetURLLoaderFactory() override {
      return loader_factory;
    }

#if !BUILDFLAG(IS_ANDROID) && !BUILDFLAG(IS_IOS)
    base::OnceCallback<base::Time()> GetFirstRunSentinelCreationTimeCallback()
        override {
      return base::BindLambdaForTesting([this]() { return first_run_time_; });
    }
#endif

    base::FilePath user_data_dir_;
    base::Time first_run_time_;
    raw_ptr<network::mojom::URLLoaderFactory> loader_factory = nullptr;
  };

  void CreateReferralsService() {
    auto test_delegate = std::make_unique<TestBraveReferralsServiceDelegate>();
    test_delegate->user_data_dir_ = temp_dir_.GetPath();
    test_delegate->loader_factory = shared_url_loader_factory_.get();
    test_delegate->first_run_time_ = first_run_time_;

    referrals_service_ = std::make_unique<BraveReferralsService>(
        &pref_service_, "test", "test-api-key");
    referrals_service_->set_delegate(std::move(test_delegate));
  }

  // Starts the service and supplies the test promo code. On iOS the embedder
  // provides the promo code, elsewhere it is read from the promo code file.
  void StartReferralsService() {
    referrals_service_->Start();
#if BUILDFLAG(IS_IOS)
    referrals_service_->SetPromoCode(kTestPromoCode);
#endif
  }

 protected:
#if BUILDFLAG(USE_BLINK)
  content::BrowserTaskEnvironment task_environment_;
#else
  web::WebTaskEnvironment task_environment_;
#endif  // BUILDFLAG(USE_BLINK)
  base::Time first_run_time_ = base::Time::Now();
  network::TestURLLoaderFactory url_loader_factory_;
  TestingPrefServiceSimple pref_service_;
  scoped_refptr<network::SharedURLLoaderFactory> shared_url_loader_factory_;
  base::ScopedTempDir temp_dir_;
  std::unique_ptr<BraveReferralsService> referrals_service_;
  size_t request_count_ = 0;
  size_t conversion_request_count_ = 0;
  std::string conversion_request_body_;
  bool init_callback_called_ = false;
  std::string received_download_id_;
  BraveReferralsService::ReferralInitializedCallback
      referral_initialized_callback_;
};

TEST_F(BraveReferralsServiceTest, InitAndActivity) {
  CreateReferralsService();
  StartReferralsService();

  task_environment_.FastForwardBy(base::Minutes(1));

  EXPECT_TRUE(init_callback_called_);
  EXPECT_EQ(received_download_id_, kTestDownloadId);

  EXPECT_EQ(pref_service_.GetString(kReferralDownloadID), kTestDownloadId);
  EXPECT_TRUE(pref_service_.GetBoolean(kReferralInitialization));
  EXPECT_EQ(request_count_, 1u);

  task_environment_.FastForwardBy(base::Days(35));

  EXPECT_FALSE(pref_service_.HasPrefPath(kReferralAttemptTimestamp));
  EXPECT_FALSE(pref_service_.HasPrefPath(kReferralAttemptCount));
  EXPECT_GE(request_count_, 2u);
}

TEST_F(BraveReferralsServiceTest, StatsDisabledAtInit) {
  pref_service_.SetBoolean(kStatsReportingEnabled, false);

  CreateReferralsService();
  StartReferralsService();

  task_environment_.FastForwardBy(base::Minutes(1));

  EXPECT_TRUE(init_callback_called_);
  EXPECT_EQ(received_download_id_, std::string());

  task_environment_.FastForwardBy(base::Days(35));

  EXPECT_EQ(request_count_, 0u);
}

TEST_F(BraveReferralsServiceTest, StatsDisabledAfterInit) {
  CreateReferralsService();
  StartReferralsService();

  task_environment_.FastForwardBy(base::Minutes(1));

  EXPECT_TRUE(init_callback_called_);
  EXPECT_EQ(received_download_id_, kTestDownloadId);

  EXPECT_EQ(pref_service_.GetString(kReferralDownloadID), kTestDownloadId);
  EXPECT_TRUE(pref_service_.GetBoolean(kReferralInitialization));
  EXPECT_EQ(request_count_, 1u);

  pref_service_.SetBoolean(kStatsReportingEnabled, false);

  task_environment_.FastForwardBy(base::Days(35));

  EXPECT_GE(request_count_, 1u);
}

#if BUILDFLAG(IS_ANDROID)

namespace {
constexpr char kTestGbraid[] = "GBRAIDTEST";
}  // namespace

TEST_F(BraveReferralsServiceTest, AndroidConversionNotSentWithoutGbraid) {
  CreateReferralsService();
  referrals_service_->Start();

  task_environment_.FastForwardBy(base::Minutes(1));

  EXPECT_EQ(conversion_request_count_, 0u);
}

// The run that captures the gbraid must not report: Start() reads the pref
// before the referrer fetch it kicks off can possibly have written it.
TEST_F(BraveReferralsServiceTest, AndroidConversionNotSentOnCaptureRun) {
  CreateReferralsService();
  referrals_service_->Start();

  // Stands in for the async referrer arriving later in the same run.
  pref_service_.SetString(kReferralAndroidGbraid, kTestGbraid);

  task_environment_.FastForwardBy(base::Minutes(1));

  EXPECT_EQ(conversion_request_count_, 0u);
  EXPECT_EQ(pref_service_.GetString(kReferralAndroidGbraid), kTestGbraid);
}

TEST_F(BraveReferralsServiceTest, AndroidFirstOpenSentImmediately) {
  CreateReferralsService();
  referrals_service_->Start();
  task_environment_.FastForwardBy(base::Minutes(1));
  ASSERT_EQ(conversion_request_count_, 0u);

  referrals_service_->OnAndroidBraveReferrerReadyForTesting(kTestGbraid);
  task_environment_.FastForwardBy(base::Minutes(1));

  EXPECT_EQ(conversion_request_count_, 1u);
  // Stashed for MaybeReportAndroidConversion() to report second_open later.
  EXPECT_EQ(pref_service_.GetString(kReferralAndroidGbraid), kTestGbraid);

  base::DictValue body = base::test::ParseJsonDict(conversion_request_body_);
  ASSERT_TRUE(body.FindString("app_event_name"));
  EXPECT_EQ(*body.FindString("app_event_name"), "brave_first_open");
  ASSERT_TRUE(body.FindString("gbraid"));
  EXPECT_EQ(*body.FindString("gbraid"), kTestGbraid);
  ASSERT_TRUE(body.FindString("timestamp"));
  EXPECT_FALSE(body.FindString("timestamp")->empty());
  ASSERT_TRUE(body.FindString("app_version"));
  EXPECT_FALSE(body.FindString("app_version")->empty());
  ASSERT_TRUE(body.FindString("os_version"));
  EXPECT_FALSE(body.FindString("os_version")->empty());
  ASSERT_TRUE(body.FindString("sdk_version"));
  EXPECT_FALSE(body.FindString("sdk_version")->empty());
}

TEST_F(BraveReferralsServiceTest, AndroidFirstOpenThenSecondOpenOnNextRun) {
  CreateReferralsService();
  referrals_service_->Start();
  referrals_service_->OnAndroidBraveReferrerReadyForTesting(kTestGbraid);
  task_environment_.FastForwardBy(base::Minutes(1));
  ASSERT_EQ(conversion_request_count_, 1u);

  base::DictValue first_open_body =
      base::test::ParseJsonDict(conversion_request_body_);
  ASSERT_TRUE(first_open_body.FindString("timestamp"));
  const std::string first_open_timestamp =
      *first_open_body.FindString("timestamp");

  // Advance time so a bug that recomputes the timestamp for second_open
  // (instead of echoing the stashed value) would be caught.
  task_environment_.FastForwardBy(base::Minutes(1));

  referrals_service_.reset();
  CreateReferralsService();
  referrals_service_->Start();
  task_environment_.FastForwardBy(base::Minutes(1));

  EXPECT_EQ(conversion_request_count_, 2u);
  EXPECT_TRUE(pref_service_.GetString(kReferralAndroidGbraid).empty());

  base::DictValue body = base::test::ParseJsonDict(conversion_request_body_);
  ASSERT_TRUE(body.FindString("app_event_name"));
  EXPECT_EQ(*body.FindString("app_event_name"), "brave_second_open");
  ASSERT_TRUE(body.FindString("gbraid"));
  EXPECT_EQ(*body.FindString("gbraid"), kTestGbraid);
  ASSERT_TRUE(body.FindString("timestamp"));
  EXPECT_EQ(*body.FindString("timestamp"), first_open_timestamp);
}

TEST_F(BraveReferralsServiceTest, AndroidFirstOpenDroppedWhenStatsDisabled) {
  pref_service_.SetBoolean(kStatsReportingEnabled, false);

  CreateReferralsService();
  referrals_service_->Start();
  referrals_service_->OnAndroidBraveReferrerReadyForTesting(kTestGbraid);
  task_environment_.FastForwardBy(base::Minutes(1));

  EXPECT_EQ(conversion_request_count_, 0u);
  // Still stashed in case stats reporting is re-enabled before the next run.
  EXPECT_EQ(pref_service_.GetString(kReferralAndroidGbraid), kTestGbraid);
}

TEST_F(BraveReferralsServiceTest, AndroidConversionSentOnFollowingRun) {
  const base::Time first_open_timestamp = base::Time::Now();
  pref_service_.SetString(kReferralAndroidGbraid, kTestGbraid);
  pref_service_.SetTime(kReferralAndroidFirstOpenTimestamp,
                        first_open_timestamp);

  CreateReferralsService();
  referrals_service_->Start();

  task_environment_.FastForwardBy(base::Minutes(1));

  EXPECT_EQ(conversion_request_count_, 1u);
  EXPECT_TRUE(pref_service_.GetString(kReferralAndroidGbraid).empty());

  base::DictValue body = base::test::ParseJsonDict(conversion_request_body_);
  ASSERT_TRUE(body.FindString("app_event_name"));
  EXPECT_EQ(*body.FindString("app_event_name"), "brave_second_open");
  ASSERT_TRUE(body.FindString("gbraid"));
  EXPECT_EQ(*body.FindString("gbraid"), kTestGbraid);
  ASSERT_TRUE(body.FindString("timestamp"));
  EXPECT_EQ(*body.FindString("timestamp"),
            base::NumberToString(
                first_open_timestamp.InMillisecondsSinceUnixEpoch()));
  ASSERT_TRUE(body.FindString("app_version"));
  EXPECT_FALSE(body.FindString("app_version")->empty());
  ASSERT_TRUE(body.FindString("os_version"));
  EXPECT_FALSE(body.FindString("os_version")->empty());
  ASSERT_TRUE(body.FindString("sdk_version"));
  EXPECT_FALSE(body.FindString("sdk_version")->empty());
}

TEST_F(BraveReferralsServiceTest, AndroidConversionSentOnlyOnce) {
  pref_service_.SetString(kReferralAndroidGbraid, kTestGbraid);
  pref_service_.SetTime(kReferralAndroidFirstOpenTimestamp, base::Time::Now());

  CreateReferralsService();
  referrals_service_->Start();
  task_environment_.FastForwardBy(base::Minutes(1));
  ASSERT_EQ(conversion_request_count_, 1u);

  // A subsequent run finds nothing left to report.
  referrals_service_.reset();
  CreateReferralsService();
  referrals_service_->Start();
  task_environment_.FastForwardBy(base::Minutes(1));

  EXPECT_EQ(conversion_request_count_, 1u);
}

TEST_F(BraveReferralsServiceTest, AndroidConversionDroppedWhenStatsDisabled) {
  pref_service_.SetString(kReferralAndroidGbraid, kTestGbraid);
  pref_service_.SetTime(kReferralAndroidFirstOpenTimestamp, base::Time::Now());
  pref_service_.SetBoolean(kStatsReportingEnabled, false);

  CreateReferralsService();
  referrals_service_->Start();

  task_environment_.FastForwardBy(base::Minutes(1));

  EXPECT_EQ(conversion_request_count_, 0u);
  EXPECT_TRUE(pref_service_.GetString(kReferralAndroidGbraid).empty());
}

TEST_F(BraveReferralsServiceTest, AndroidConversionDroppedOnRequestFailure) {
  pref_service_.SetString(kReferralAndroidGbraid, kTestGbraid);
  pref_service_.SetTime(kReferralAndroidFirstOpenTimestamp, base::Time::Now());
  url_loader_factory_.SetInterceptor(
      base::BindLambdaForTesting([&](const network::ResourceRequest& request) {
        if (request.url.path() == kBraveConversionPath) {
          conversion_request_count_++;
        }
        url_loader_factory_.AddResponse(request.url.spec(), std::string(),
                                        net::HTTP_INTERNAL_SERVER_ERROR);
      }));

  CreateReferralsService();
  referrals_service_->Start();

  task_environment_.FastForwardBy(base::Minutes(1));

  EXPECT_EQ(conversion_request_count_, 1u);
  EXPECT_TRUE(pref_service_.GetString(kReferralAndroidGbraid).empty());
}

#endif  // BUILDFLAG(IS_ANDROID)

TEST_F(BraveReferralsServiceTest, GetPromoCode) {
  CreateReferralsService();
  EXPECT_EQ(referrals_service_->GetPromoCode(), std::string());

  pref_service_.SetString(kReferralPromoCode, kTestPromoCode);
  EXPECT_EQ(referrals_service_->GetPromoCode(), kTestPromoCode);

  pref_service_.ClearPref(kReferralPromoCode);
  EXPECT_EQ(referrals_service_->GetPromoCode(), std::string());
}

#if BUILDFLAG(IS_IOS)
TEST_F(BraveReferralsServiceTest, NoInitWithoutPromoCode) {
  CreateReferralsService();
  referrals_service_->Start();

  task_environment_.FastForwardBy(base::Minutes(1));

  EXPECT_FALSE(init_callback_called_);
  EXPECT_FALSE(pref_service_.GetBoolean(kReferralInitialization));
  EXPECT_EQ(request_count_, 0u);
}

TEST_F(BraveReferralsServiceTest, PromoCodeSetBeforeStart) {
  CreateReferralsService();
  referrals_service_->SetPromoCode(kTestPromoCode);
  referrals_service_->Start();

  task_environment_.FastForwardBy(base::Minutes(1));

  EXPECT_TRUE(init_callback_called_);
  EXPECT_EQ(received_download_id_, kTestDownloadId);
  EXPECT_EQ(pref_service_.GetString(kReferralPromoCode), kTestPromoCode);
  EXPECT_EQ(request_count_, 1u);
}

TEST_F(BraveReferralsServiceTest, PromoCodeIsTrimmed) {
  CreateReferralsService();
  referrals_service_->Start();
  referrals_service_->SetPromoCode(std::string(" ") + kTestPromoCode + "\n");

  task_environment_.FastForwardBy(base::Minutes(1));

  EXPECT_EQ(pref_service_.GetString(kReferralPromoCode), kTestPromoCode);
}

TEST_F(BraveReferralsServiceTest, DefaultPromoCodeSkipsInit) {
  CreateReferralsService();
  referrals_service_->Start();
  referrals_service_->SetPromoCode("BRV001");

  task_environment_.FastForwardBy(base::Minutes(1));

  EXPECT_TRUE(init_callback_called_);
  EXPECT_EQ(received_download_id_, std::string());
  EXPECT_EQ(pref_service_.GetString(kReferralPromoCode), "BRV001");
  EXPECT_TRUE(pref_service_.GetBoolean(kReferralInitialization));
  EXPECT_EQ(request_count_, 0u);
}

TEST_F(BraveReferralsServiceTest, PromoCodeIgnoredAfterInit) {
  CreateReferralsService();
  StartReferralsService();

  task_environment_.FastForwardBy(base::Minutes(1));
  ASSERT_EQ(request_count_, 1u);

  referrals_service_->SetPromoCode("OTHER123");
  task_environment_.FastForwardBy(base::Minutes(1));

  EXPECT_EQ(pref_service_.GetString(kReferralPromoCode), kTestPromoCode);
  EXPECT_EQ(request_count_, 1u);
}

TEST_F(BraveReferralsServiceTest, PendingPromoCodeResumedOnStart) {
  // A promo code was supplied on a previous run but initialization never
  // completed.
  pref_service_.SetString(kReferralPromoCode, kTestPromoCode);

  CreateReferralsService();
  referrals_service_->Start();

  task_environment_.FastForwardBy(base::Minutes(1));

  EXPECT_TRUE(init_callback_called_);
  EXPECT_EQ(received_download_id_, kTestDownloadId);
  EXPECT_EQ(request_count_, 1u);
}
#endif  // BUILDFLAG(IS_IOS)

#if BUILDFLAG(IS_ANDROID) || BUILDFLAG(IS_IOS)
TEST_F(BraveReferralsServiceTest, FirstRunTimestampStored) {
  ASSERT_TRUE(pref_service_.GetTime(kReferralFirstRunTimestamp).is_null());

  CreateReferralsService();
  referrals_service_->Start();

  const base::Time first_run_timestamp =
      pref_service_.GetTime(kReferralFirstRunTimestamp);
  EXPECT_EQ(first_run_timestamp, base::Time::Now());

  // A later run keeps the original first run timestamp.
  referrals_service_.reset();
  task_environment_.FastForwardBy(base::Days(1));
  CreateReferralsService();
  referrals_service_->Start();

  EXPECT_EQ(pref_service_.GetTime(kReferralFirstRunTimestamp),
            first_run_timestamp);
}
#endif  // BUILDFLAG(IS_ANDROID) || BUILDFLAG(IS_IOS)

#if BUILDFLAG(IS_ANDROID)
TEST(BraveReferralsServicePrefsMigrationTest, MigratesFirstRunTimestamp) {
  TestingPrefServiceSimple pref_service;
  RegisterPrefsForBraveReferralsService(pref_service.registry());
  RegisterPrefsForBraveReferralsServiceForMigration(pref_service.registry());

  const base::Time first_run_timestamp = base::Time::Now() - base::Days(10);
  pref_service.SetTime(kReferralAndroidFirstRunTimestampDeprecated,
                       first_run_timestamp);

  MigrateObsoletePrefsForBraveReferralsService(&pref_service);

  EXPECT_EQ(pref_service.GetTime(kReferralFirstRunTimestamp),
            first_run_timestamp);
  EXPECT_FALSE(
      pref_service.HasPrefPath(kReferralAndroidFirstRunTimestampDeprecated));
}

TEST(BraveReferralsServicePrefsMigrationTest, NoDeprecatedFirstRunTimestamp) {
  TestingPrefServiceSimple pref_service;
  RegisterPrefsForBraveReferralsService(pref_service.registry());
  RegisterPrefsForBraveReferralsServiceForMigration(pref_service.registry());

  MigrateObsoletePrefsForBraveReferralsService(&pref_service);

  EXPECT_FALSE(pref_service.HasPrefPath(kReferralFirstRunTimestamp));
}
#endif  // BUILDFLAG(IS_ANDROID)

// The finalization checks timer interval is drawn from a geometric
// distribution, which can return 0 or a handful of seconds. Such an interval
// would make the repeating timer refire immediately (and, for 0, forever), so
// it has to be clamped to a non-zero minimum.
TEST(BraveReferralsServiceIntervalTest, FinalizationChecksIntervalIsClamped) {
  EXPECT_EQ(BraveReferralsService::GetFinalizationChecksInterval(0),
            base::Hours(1));
  EXPECT_EQ(BraveReferralsService::GetFinalizationChecksInterval(1),
            base::Hours(1));
  EXPECT_EQ(BraveReferralsService::GetFinalizationChecksInterval(
                base::Hours(1).InSeconds() - 1),
            base::Hours(1));
  EXPECT_EQ(BraveReferralsService::GetFinalizationChecksInterval(
                base::Days(1).InSeconds()),
            base::Days(1));
}

}  // namespace brave
