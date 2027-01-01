// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/ntp_background_images/browser/sponsored_content/site/sponsored_sites_provider.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/check.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/functional/callback.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ptr.h"
#include "base/strings/string_util.h"
#include "base/task/cancelable_task_tracker.h"
#include "base/test/bind.h"
#include "base/test/run_until.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "base/test/values_test_util.h"
#include "base/time/time.h"
#include "brave/components/brave_ads/core/public/prefs/pref_names.h"
#include "brave/components/brave_ads/core/public/prefs/pref_registry.h"
#include "brave/components/brave_rewards/core/buildflags/buildflags.h"
#include "brave/components/ntp_background_images/browser/mojom/ntp_background_images.mojom.h"
#include "brave/components/ntp_background_images/browser/sponsored_content/site/ntp_sponsored_sites_data.h"
#include "brave/components/ntp_background_images/browser/test/fake_ntp_background_images_service.h"
#include "brave/components/ntp_background_images/common/pref_names.h"
#include "brave/components/ntp_background_images/common/view_counter_pref_registry.h"
#include "brave/components/sponsored_content/test/fake_sponsored_content_service.h"
#include "components/history/core/browser/history_database_params.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/browser/history_service_observer.h"
#include "components/history/core/browser/history_types.h"
#include "components/history/core/browser/visit_delegate.h"
#include "components/history/core/test/history_client_fake_bookmarks.h"
#include "components/history/core/test/history_service_test_util.h"
#include "components/history/core/test/test_history_database.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/testing_pref_service.h"
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/abseil-cpp/absl/strings/str_format.h"
#include "url/gurl.h"

#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
#include "brave/components/brave_rewards/core/pref_names.h"
#include "brave/components/brave_rewards/core/pref_registry.h"
#endif  // BUILDFLAG(ENABLE_BRAVE_REWARDS)

namespace ntp_background_images {

namespace {

constexpr char kTestSponsoredSitesUrlPrefix[] =
    "chrome://branded-wallpaper/sponsored-images/";

struct SponsoredSiteTileSpec {
  std::string title;
  std::string target_url;
};

NTPSponsoredSitesData CreateSponsoredSitesData(
    const base::FilePath& installed_dir,
    const std::vector<SponsoredSiteTileSpec>& tiles) {
  std::vector<std::string> tile_json_strings;
  for (const auto& tile : tiles) {
    const base::FilePath image_dir = installed_dir.AppendASCII(tile.title);
    CHECK(base::CreateDirectory(image_dir));
    CHECK(base::WriteFile(image_dir.AppendASCII("logo.webp"), ""));

    tile_json_strings.push_back(absl::StrFormat(
        R"(
        {
          "version": 1,
          "title": "%s",
          "adDisclosure": "baz",
          "targetUrl": "%s",
          "image": {
            "relativeUrl": "%s/logo.webp"
          }
        })",
        tile.title, tile.target_url, tile.title));
  }

  const base::DictValue dict = base::test::ParseJsonDict(absl::StrFormat(
      R"(
      {
        "schemaVersion": 1,
        "tiles": [%s]
      })",
      base::JoinString(tile_json_strings, ",")));

  return NTPSponsoredSitesData(dict, installed_dir,
                               kTestSponsoredSitesUrlPrefix);
}

NTPSponsoredSitesData CreateSponsoredSitesData(
    const base::FilePath& installed_dir,
    const std::string& title,
    const std::string& target_url) {
  return CreateSponsoredSitesData(installed_dir,
                                  {SponsoredSiteTileSpec{title, target_url}});
}

}  // namespace

class SponsoredSitesProviderTest : public testing::Test {
 public:
  void SetUp() override {
    RegisterProfilePrefs(profile_prefs_.registry());
    brave_ads::RegisterProfilePrefs(profile_prefs_.registry());
#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
    brave_rewards::RegisterProfilePrefs(profile_prefs_.registry());
#endif  // BUILDFLAG(ENABLE_BRAVE_REWARDS)

    NTPBackgroundImagesService::RegisterLocalStatePrefsForMigration(
        local_state_.registry());
    sponsored_content_service_ = std::make_unique<
        sponsored_content::test::FakeSponsoredContentService>();
    background_images_service_ =
        std::make_unique<FakeNTPBackgroundImagesService>(
            /*component_update_service=*/nullptr, *sponsored_content_service_);

    ASSERT_TRUE(installed_dir_.CreateUniqueTempDir());

    ASSERT_TRUE(history_dir_.CreateUniqueTempDir());
    auto history_client =
        std::make_unique<history::HistoryClientFakeBookmarks>();
    history_client_ = history_client.get();
    history_service_ = std::make_unique<history::HistoryService>(
        std::move(history_client), /*visit_delegate=*/nullptr,
        /*device_info_tracker=*/nullptr,
        /*local_device_info_provider=*/nullptr);
    history_service_->Init(
        history::TestHistoryDatabaseParamsForPath(history_dir_.GetPath()));
    history::BlockUntilHistoryProcessesPendingRequests(history_service_.get());
  }

  // Ensures the backend has no pending work on its own sequence before the
  // temp directory it reads from is torn down.
  void TearDown() override {
    history::BlockUntilHistoryProcessesPendingRequests(history_service_.get());
    history_client_ = nullptr;
    history_service_.reset();
  }

  std::unique_ptr<SponsoredSitesProvider> CreateProvider() {
    return std::make_unique<SponsoredSitesProvider>(
        profile_prefs_, background_images_service_.get(), *history_service_);
  }

  std::vector<mojom::SponsoredSitePtr> GetSites(
      SponsoredSitesProvider& provider) {
    base::test::TestFuture<std::vector<mojom::SponsoredSitePtr>> future;
    provider.GetSites(future.GetCallback());
    return future.Take();
  }

  // Sets `target_url` as the sole sponsored site and waits for its History
  // lookup to resolve. The lookup is only kicked off by `GetSites()` itself,
  // so an initial call is needed before the tracker has anything pending.
  // Waits on the tracker's pending-task state rather than the sites-updated
  // callback, since that callback is skipped when nothing changed from the
  // fail-closed default.
  bool GetHasGenuineVisit(SponsoredSitesProvider& provider,
                          const std::string& target_url) {
    background_images_service_->SetSponsoredSitesData(
        std::make_unique<NTPSponsoredSitesData>(CreateSponsoredSitesData(
            installed_dir_.GetPath(), "foo", target_url)));
    WaitForGenuineVisitQueries(provider);

    return GetHasGenuineVisit(provider);
  }

  bool GetHasGenuineVisit(SponsoredSitesProvider& provider) {
    auto sites = GetSites(provider);
    CHECK_EQ(sites.size(), 1u);
    return sites[0]->has_genuine_visit;
  }

  void WaitForGenuineVisitQueries(SponsoredSitesProvider& provider) {
    GetSites(provider);
    EXPECT_TRUE(base::test::RunUntil(
        [&] { return !provider.HasPendingGenuineVisitQueriesForTesting(); }));
  }

  void DeleteUrlsAndWaitForSitesUpdated(SponsoredSitesProvider& provider,
                                        const std::vector<GURL>& urls) {
    WaitForSitesUpdated(provider, base::BindLambdaForTesting([&] {
                          history_service_->DeleteURLs(urls);
                        }));
  }

  void ExpireHistoryAndWaitForSitesUpdated(SponsoredSitesProvider& provider,
                                           base::Time begin_time) {
    WaitForSitesUpdated(provider, base::BindLambdaForTesting(
                                      [&] { ExpireHistory(begin_time); }));
  }

  void ExpireHistory(base::Time begin_time) {
    base::CancelableTaskTracker task_tracker;
    history_service_->ExpireHistoryBetween(
        /*restrict_urls=*/{}, /*restrict_app_id=*/std::nullopt, begin_time,
        base::Time::Max(), /*user_initiated=*/true, base::DoNothing(),
        &task_tracker);
    history::BlockUntilHistoryProcessesPendingRequests(history_service_.get());
  }

  // Resets the callback afterwards so that the History lookups made by later
  // `GetSites()` calls cannot invoke it again.
  void WaitForSitesUpdated(SponsoredSitesProvider& provider,
                           base::OnceClosure delete_history) {
    base::test::TestFuture<void> test_future;
    provider.SetSitesUpdatedCallback(test_future.GetRepeatingCallback());
    std::move(delete_history).Run();
    EXPECT_TRUE(test_future.Wait())
        << "Sites updated callback was not invoked after history deletion";
    provider.SetSitesUpdatedCallback(base::NullCallback());
  }

 protected:
  base::test::TaskEnvironment task_environment_;
  sync_preferences::TestingPrefServiceSyncable profile_prefs_;
  TestingPrefServiceSimple local_state_;
  base::ScopedTempDir installed_dir_;
  std::unique_ptr<sponsored_content::test::FakeSponsoredContentService>
      sponsored_content_service_;
  std::unique_ptr<FakeNTPBackgroundImagesService> background_images_service_;
  base::ScopedTempDir history_dir_;
  std::unique_ptr<history::HistoryService> history_service_;
  raw_ptr<history::HistoryClientFakeBookmarks> history_client_ = nullptr;
};

TEST_F(SponsoredSitesProviderTest, ReturnsNoSitesWhenSponsoredSitesDisabled) {
  profile_prefs_.SetBoolean(brave_ads::prefs::kSponsoredEnabled, false);

  auto provider = CreateProvider();
  background_images_service_->SetSponsoredSitesData(
      std::make_unique<NTPSponsoredSitesData>(CreateSponsoredSitesData(
          installed_dir_.GetPath(), "foo", "https://foo.com")));

  EXPECT_THAT(GetSites(*provider), testing::IsEmpty());
}

TEST_F(SponsoredSitesProviderTest, ReturnsNoSitesWhenNoSponsoredSitesData) {
  auto provider = CreateProvider();

  EXPECT_THAT(GetSites(*provider), testing::IsEmpty());
}

TEST_F(SponsoredSitesProviderTest, ReturnsEligibleSites) {
  auto provider = CreateProvider();
  background_images_service_->SetSponsoredSitesData(
      std::make_unique<NTPSponsoredSitesData>(CreateSponsoredSitesData(
          installed_dir_.GetPath(),
          {SponsoredSiteTileSpec{"foo", "https://foo.com"},
           SponsoredSiteTileSpec{"bar", "https://bar.com"}})));

  EXPECT_THAT(GetSites(*provider),
              testing::ElementsAre(testing::Pointee(testing::Field(
                                       &mojom::SponsoredSite::title, "foo")),
                                   testing::Pointee(testing::Field(
                                       &mojom::SponsoredSite::title, "bar"))));
}

#if BUILDFLAG(ENABLE_BRAVE_REWARDS)
TEST_F(SponsoredSitesProviderTest, ReturnsNoSitesWhenRewardsWalletConnected) {
  profile_prefs_.SetString(brave_rewards::prefs::kExternalWalletType, "uphold");

  auto provider = CreateProvider();
  background_images_service_->SetSponsoredSitesData(
      std::make_unique<NTPSponsoredSitesData>(CreateSponsoredSitesData(
          installed_dir_.GetPath(), "foo", "https://foo.com")));

  EXPECT_THAT(GetSites(*provider), testing::IsEmpty());
}
#endif  // BUILDFLAG(ENABLE_BRAVE_REWARDS)

TEST_F(SponsoredSitesProviderTest,
       InvokesCallbackWhenSponsoredSitesDataUpdates) {
  auto provider = CreateProvider();

  bool callback_invoked = false;
  provider->SetSitesUpdatedCallback(base::BindLambdaForTesting(
      [&callback_invoked] { callback_invoked = true; }));

  background_images_service_->SetSponsoredSitesData(
      std::make_unique<NTPSponsoredSitesData>(CreateSponsoredSitesData(
          installed_dir_.GetPath(), "foo", "https://foo.com")));

  EXPECT_TRUE(callback_invoked);
}

TEST_F(SponsoredSitesProviderTest, NoGenuineVisitWhenAdvertiserHasNoHistory) {
  auto provider = CreateProvider();

  EXPECT_FALSE(GetHasGenuineVisit(*provider, "https://foo.com"));
}

TEST_F(SponsoredSitesProviderTest, GenuineVisitWhenAdvertiserWasVisited) {
  auto provider = CreateProvider();
  history_service_->AddPage(GURL("https://foo.com/"), base::Time::Now(),
                            history::VisitSource::SOURCE_BROWSED);

  EXPECT_TRUE(GetHasGenuineVisit(*provider, "https://foo.com"));
}

TEST_F(SponsoredSitesProviderTest, GenuineVisitMatchesByHostNotExactUrl) {
  auto provider = CreateProvider();
  history_service_->AddPage(GURL("https://foo.com/some/page?q=1"),
                            base::Time::Now(),
                            history::VisitSource::SOURCE_BROWSED);

  EXPECT_TRUE(GetHasGenuineVisit(*provider, "https://foo.com"));
}

TEST_F(SponsoredSitesProviderTest, GenuineVisitMatchesWwwVariant) {
  auto provider = CreateProvider();
  history_service_->AddPage(GURL("https://www.foo.com/"), base::Time::Now(),
                            history::VisitSource::SOURCE_BROWSED);

  EXPECT_TRUE(GetHasGenuineVisit(*provider, "https://foo.com"));
}

TEST_F(SponsoredSitesProviderTest, PreservesGenuineVisitAcrossRoutineRefresh) {
  auto provider = CreateProvider();
  history_service_->AddPage(GURL("https://foo.com/"), base::Time::Now(),
                            history::VisitSource::SOURCE_BROWSED);
  ASSERT_TRUE(GetHasGenuineVisit(*provider, "https://foo.com"));

  // A routine refresh re-fetches the same sponsored sites data.
  background_images_service_->SetSponsoredSitesData(
      std::make_unique<NTPSponsoredSitesData>(CreateSponsoredSitesData(
          installed_dir_.GetPath(), "foo", "https://foo.com")));

  auto sites = GetSites(*provider);
  ASSERT_EQ(sites.size(), 1u);
  EXPECT_TRUE(sites[0]->has_genuine_visit);
}

TEST_F(SponsoredSitesProviderTest, ClearsGenuineVisitWhenHistoryIsDeleted) {
  auto provider = CreateProvider();
  history_service_->AddPage(GURL("https://foo.com/"), base::Time::Now(),
                            history::VisitSource::SOURCE_BROWSED);
  ASSERT_TRUE(GetHasGenuineVisit(*provider, "https://foo.com"));

  DeleteUrlsAndWaitForSitesUpdated(*provider, {GURL("https://foo.com/")});

  EXPECT_FALSE(GetHasGenuineVisit(*provider, "https://foo.com"));
}

TEST_F(SponsoredSitesProviderTest,
       ClearsGenuineVisitWhenWwwVariantHistoryIsDeleted) {
  auto provider = CreateProvider();
  history_service_->AddPage(GURL("https://www.foo.com/"), base::Time::Now(),
                            history::VisitSource::SOURCE_BROWSED);
  ASSERT_TRUE(GetHasGenuineVisit(*provider, "https://foo.com"));

  DeleteUrlsAndWaitForSitesUpdated(*provider, {GURL("https://www.foo.com/")});

  EXPECT_FALSE(GetHasGenuineVisit(*provider, "https://foo.com"));
}

TEST_F(SponsoredSitesProviderTest,
       ClearsGenuineVisitWhenBookmarkedUrlHistoryIsDeleted) {
  auto provider = CreateProvider();
  history_client_->AddBookmark(GURL("https://foo.com/"));
  history_service_->AddPage(GURL("https://foo.com/"), base::Time::Now(),
                            history::VisitSource::SOURCE_BROWSED);
  ASSERT_TRUE(GetHasGenuineVisit(*provider, "https://foo.com"));

  ExpireHistoryAndWaitForSitesUpdated(*provider,
                                      base::Time::Now() - base::Hours(1));

  EXPECT_FALSE(GetHasGenuineVisit(*provider, "https://foo.com"));
}

TEST_F(SponsoredSitesProviderTest,
       ClearsGenuineVisitWhenHistoryIsDeletedWithoutSitesUpdatedCallback) {
  auto provider = CreateProvider();
  history_service_->AddPage(GURL("https://foo.com/"), base::Time::Now(),
                            history::VisitSource::SOURCE_BROWSED);
  ASSERT_TRUE(GetHasGenuineVisit(*provider, "https://foo.com"));

  history_service_->DeleteURLs({GURL("https://foo.com/")});
  history::BlockUntilHistoryProcessesPendingRequests(history_service_.get());

  EXPECT_FALSE(GetHasGenuineVisit(*provider, "https://foo.com"));
}

TEST_F(SponsoredSitesProviderTest,
       DoesNotInvokeCallbackWhenHistoryIsDeletedWithoutGenuineVisit) {
  auto provider = CreateProvider();
  ASSERT_FALSE(GetHasGenuineVisit(*provider, "https://foo.com"));
  bool callback_invoked = false;
  provider->SetSitesUpdatedCallback(base::BindLambdaForTesting(
      [&callback_invoked] { callback_invoked = true; }));

  history_service_->DeleteURLs({GURL("https://bar.com/")});
  history::BlockUntilHistoryProcessesPendingRequests(history_service_.get());

  EXPECT_FALSE(callback_invoked);
}

TEST_F(SponsoredSitesProviderTest,
       KeepsGenuineVisitWhenHistoryExpiresAutomatically) {
  auto provider = CreateProvider();
  history_service_->AddPage(GURL("https://foo.com/"), base::Time::Now(),
                            history::VisitSource::SOURCE_BROWSED);
  ASSERT_TRUE(GetHasGenuineVisit(*provider, "https://foo.com"));
  bool callback_invoked = false;
  provider->SetSitesUpdatedCallback(base::BindLambdaForTesting(
      [&callback_invoked] { callback_invoked = true; }));

  static_cast<history::HistoryServiceObserver&>(*provider).OnHistoryDeletions(
      history_service_.get(),
      history::DeletionInfo(history::DeletionTimeRange::Invalid(),
                            /*is_from_expiration=*/true, /*deleted_rows=*/{},
                            /*favicon_urls=*/{},
                            /*restrict_urls=*/std::nullopt));

  EXPECT_FALSE(callback_invoked);
  EXPECT_TRUE(GetHasGenuineVisit(*provider, "https://foo.com"));
}

TEST_F(SponsoredSitesProviderTest,
       DoesNotQueryHistoryAfterHistoryServiceIsDeleted) {
  auto provider = CreateProvider();
  background_images_service_->SetSponsoredSitesData(
      std::make_unique<NTPSponsoredSitesData>(CreateSponsoredSitesData(
          installed_dir_.GetPath(), "foo", "https://foo.com")));
  static_cast<history::HistoryServiceObserver&>(*provider)
      .HistoryServiceBeingDeleted(history_service_.get());

  provider->GetSites(base::DoNothing());

  EXPECT_FALSE(provider->HasPendingGenuineVisitQueriesForTesting());
}

TEST_F(SponsoredSitesProviderTest,
       CancelsPendingHistoryQueriesWhenHistoryServiceIsDeleted) {
  auto provider = CreateProvider();
  history_service_->AddPage(GURL("https://foo.com/"), base::Time::Now(),
                            history::VisitSource::SOURCE_BROWSED);
  background_images_service_->SetSponsoredSitesData(
      std::make_unique<NTPSponsoredSitesData>(CreateSponsoredSitesData(
          installed_dir_.GetPath(), "foo", "https://foo.com")));
  bool callback_invoked = false;
  provider->SetSitesUpdatedCallback(base::BindLambdaForTesting(
      [&callback_invoked] { callback_invoked = true; }));
  provider->GetSites(base::DoNothing());
  ASSERT_TRUE(provider->HasPendingGenuineVisitQueriesForTesting());

  static_cast<history::HistoryServiceObserver&>(*provider)
      .HistoryServiceBeingDeleted(history_service_.get());

  history::BlockUntilHistoryProcessesPendingRequests(history_service_.get());
  EXPECT_FALSE(callback_invoked);
  auto sites = GetSites(*provider);
  ASSERT_EQ(sites.size(), 1u);
  EXPECT_FALSE(sites[0]->has_genuine_visit);
}

TEST_F(SponsoredSitesProviderTest,
       CancelsPendingGenuineVisitRevalidationWhenHistoryServiceIsDeleted) {
  auto provider = CreateProvider();
  history_service_->AddPage(GURL("https://foo.com/"), base::Time::Now(),
                            history::VisitSource::SOURCE_BROWSED);
  ASSERT_TRUE(GetHasGenuineVisit(*provider, "https://foo.com"));
  bool callback_invoked = false;
  provider->SetSitesUpdatedCallback(base::BindLambdaForTesting(
      [&callback_invoked] { callback_invoked = true; }));
  history_service_->DeleteURLs({GURL("https://foo.com/")});
  history::BlockUntilHistoryProcessesPendingRequests(history_service_.get());
  ASSERT_TRUE(provider->HasPendingGenuineVisitQueriesForTesting());

  static_cast<history::HistoryServiceObserver&>(*provider)
      .HistoryServiceBeingDeleted(history_service_.get());

  history::BlockUntilHistoryProcessesPendingRequests(history_service_.get());
  EXPECT_FALSE(callback_invoked);
  EXPECT_TRUE(GetHasGenuineVisit(*provider));
}

TEST_F(SponsoredSitesProviderTest,
       ClearsGenuineVisitWhenSitesAreRequestedDuringGenuineVisitRevalidation) {
  auto provider = CreateProvider();
  history_service_->AddPage(GURL("https://foo.com/"), base::Time::Now(),
                            history::VisitSource::SOURCE_BROWSED);
  ASSERT_TRUE(GetHasGenuineVisit(*provider, "https://foo.com"));
  bool callback_invoked = false;
  provider->SetSitesUpdatedCallback(base::BindLambdaForTesting(
      [&callback_invoked] { callback_invoked = true; }));
  history_service_->DeleteURLs({GURL("https://foo.com/")});
  history::BlockUntilHistoryProcessesPendingRequests(history_service_.get());
  ASSERT_TRUE(provider->HasPendingGenuineVisitQueriesForTesting());

  GetSites(*provider);

  EXPECT_TRUE(base::test::RunUntil(
      [&] { return !provider->HasPendingGenuineVisitQueriesForTesting(); }));
  EXPECT_TRUE(callback_invoked);
  EXPECT_FALSE(GetHasGenuineVisit(*provider));
}

TEST_F(SponsoredSitesProviderTest, KeepsGenuineVisitWhenOtherHistoryIsDeleted) {
  auto provider = CreateProvider();
  history_service_->AddPage(GURL("https://foo.com/"), base::Time::Now(),
                            history::VisitSource::SOURCE_BROWSED);
  history_service_->AddPage(GURL("https://bar.com/"), base::Time::Now(),
                            history::VisitSource::SOURCE_BROWSED);
  background_images_service_->SetSponsoredSitesData(
      std::make_unique<NTPSponsoredSitesData>(CreateSponsoredSitesData(
          installed_dir_.GetPath(),
          {SponsoredSiteTileSpec{"foo", "https://foo.com"},
           SponsoredSiteTileSpec{"bar", "https://bar.com"}})));
  WaitForGenuineVisitQueries(*provider);
  ASSERT_THAT(GetSites(*provider),
              testing::Each(testing::Pointee(testing::Field(
                  &mojom::SponsoredSite::has_genuine_visit, true))));

  DeleteUrlsAndWaitForSitesUpdated(*provider, {GURL("https://foo.com/")});

  EXPECT_THAT(
      GetSites(*provider),
      testing::ElementsAre(
          testing::Pointee(testing::AllOf(
              testing::Field(&mojom::SponsoredSite::title, "foo"),
              testing::Field(&mojom::SponsoredSite::has_genuine_visit, false))),
          testing::Pointee(testing::AllOf(
              testing::Field(&mojom::SponsoredSite::title, "bar"),
              testing::Field(&mojom::SponsoredSite::has_genuine_visit,
                             true)))));
}

TEST_F(SponsoredSitesProviderTest,
       KeepsGenuineVisitWhenOtherPageOnSiteIsDeleted) {
  auto provider = CreateProvider();
  history_service_->AddPage(GURL("https://foo.com/a"), base::Time::Now(),
                            history::VisitSource::SOURCE_BROWSED);
  history_service_->AddPage(GURL("https://foo.com/b"), base::Time::Now(),
                            history::VisitSource::SOURCE_BROWSED);
  ASSERT_TRUE(GetHasGenuineVisit(*provider, "https://foo.com"));
  bool callback_invoked = false;
  provider->SetSitesUpdatedCallback(base::BindLambdaForTesting(
      [&callback_invoked] { callback_invoked = true; }));

  history_service_->DeleteURLs({GURL("https://foo.com/a")});
  history::BlockUntilHistoryProcessesPendingRequests(history_service_.get());
  ASSERT_TRUE(provider->HasPendingGenuineVisitQueriesForTesting());
  EXPECT_TRUE(GetHasGenuineVisit(*provider));

  EXPECT_TRUE(base::test::RunUntil(
      [&] { return !provider->HasPendingGenuineVisitQueriesForTesting(); }));
  EXPECT_FALSE(callback_invoked);
  EXPECT_TRUE(GetHasGenuineVisit(*provider));
}

TEST_F(SponsoredSitesProviderTest,
       KeepsGenuineVisitWhenOtherHostVariantRemains) {
  auto provider = CreateProvider();
  history_service_->AddPage(GURL("https://foo.com/"), base::Time::Now(),
                            history::VisitSource::SOURCE_BROWSED);
  history_service_->AddPage(GURL("https://www.foo.com/"), base::Time::Now(),
                            history::VisitSource::SOURCE_BROWSED);
  ASSERT_TRUE(GetHasGenuineVisit(*provider, "https://foo.com"));
  bool callback_invoked = false;
  provider->SetSitesUpdatedCallback(base::BindLambdaForTesting(
      [&callback_invoked] { callback_invoked = true; }));

  history_service_->DeleteURLs({GURL("https://foo.com/")});
  history::BlockUntilHistoryProcessesPendingRequests(history_service_.get());
  ASSERT_TRUE(provider->HasPendingGenuineVisitQueriesForTesting());

  EXPECT_TRUE(base::test::RunUntil(
      [&] { return !provider->HasPendingGenuineVisitQueriesForTesting(); }));
  EXPECT_FALSE(callback_invoked);
  EXPECT_TRUE(GetHasGenuineVisit(*provider));
}

TEST_F(SponsoredSitesProviderTest,
       KeepsGenuineVisitWhenOlderVisitRemainsAfterTimeRangeDeletion) {
  auto provider = CreateProvider();
  history_service_->AddPage(GURL("https://foo.com/"),
                            base::Time::Now() - base::Days(2),
                            history::VisitSource::SOURCE_BROWSED);
  history_service_->AddPage(GURL("https://foo.com/"), base::Time::Now(),
                            history::VisitSource::SOURCE_BROWSED);
  ASSERT_TRUE(GetHasGenuineVisit(*provider, "https://foo.com"));
  bool callback_invoked = false;
  provider->SetSitesUpdatedCallback(base::BindLambdaForTesting(
      [&callback_invoked] { callback_invoked = true; }));

  ExpireHistory(base::Time::Now() - base::Hours(1));
  ASSERT_TRUE(provider->HasPendingGenuineVisitQueriesForTesting());
  EXPECT_TRUE(GetHasGenuineVisit(*provider));

  EXPECT_TRUE(base::test::RunUntil(
      [&] { return !provider->HasPendingGenuineVisitQueriesForTesting(); }));
  EXPECT_FALSE(callback_invoked);
  EXPECT_TRUE(GetHasGenuineVisit(*provider));
}

TEST_F(SponsoredSitesProviderTest, ClearsGenuineVisitWhenAllHistoryIsDeleted) {
  auto provider = CreateProvider();
  history_service_->AddPage(GURL("https://foo.com/"), base::Time::Now(),
                            history::VisitSource::SOURCE_BROWSED);
  ASSERT_TRUE(GetHasGenuineVisit(*provider, "https://foo.com"));

  ExpireHistoryAndWaitForSitesUpdated(*provider, base::Time());

  EXPECT_FALSE(GetHasGenuineVisit(*provider, "https://foo.com"));
}

}  // namespace ntp_background_images
