// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/brave_shields/core/browser/ad_block_subscription_service_manager.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "base/check_op.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/functional/bind.h"
#include "base/json/values_util.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "base/values.h"
#include "brave/components/brave_shields/core/browser/ad_block_filters_provider.h"
#include "brave/components/brave_shields/core/browser/ad_block_filters_provider_manager.h"
#include "brave/components/brave_shields/core/browser/ad_block_list_p3a.h"
#include "brave/components/brave_shields/core/browser/ad_block_service.h"
#include "brave/components/brave_shields/core/browser/ad_block_subscription_download_client.h"
#include "brave/components/brave_shields/core/browser/ad_block_subscription_download_manager.h"
#include "brave/components/brave_shields/core/common/pref_names.h"
#include "components/download/public/background_service/client.h"
#include "components/download/public/background_service/download_metadata.h"
#include "components/download/public/background_service/download_params.h"
#include "components/download/public/background_service/test/mock_download_service.h"
#include "components/prefs/testing_pref_service.h"
#include "content/public/test/browser_task_environment.h"
#include "net/http/http_response_headers.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace brave_shields {

namespace {

class RebuildCounter : public AdBlockFiltersProvider::Observer {
 public:
  // AdBlockFiltersProvider::Observer:
  void OnChanged(bool is_default_engine) override {
    EXPECT_FALSE(is_default_engine);
    ++count;
  }

  int count = 0;
};

}  // namespace

// Runs downloads through the download client and the download manager. Only the
// download service is replaced.
class AdBlockSubscriptionServiceManagerTest : public testing::Test {
 protected:
  struct Download {
    std::string guid;
    GURL url;
  };

  void SetUp() override {
    ASSERT_TRUE(temp_dir_.CreateUniqueTempDir());
    RegisterPrefsForAdBlockService(local_state_.registry());

    // All lists are due for an update.
    base::DictValue subscriptions;
    for (const GURL& url : {kListA, kListB, kListC}) {
      subscriptions.Set(url.spec(), base::DictValue()
                                        .Set("enabled", true)
                                        .Set("last_update_attempt",
                                             base::TimeToValue(kLastUpdate))
                                        .Set("last_successful_update_attempt",
                                             base::TimeToValue(kLastUpdate))
                                        .Set("expires", 24));
    }
    local_state_.SetDict(prefs::kAdBlockListSubscriptions,
                         std::move(subscriptions));

    ON_CALL(download_service_, StartDownload_)
        .WillByDefault([this](download::DownloadParams& params) {
          downloads_.push_back({params.guid, params.request_params.url});
          std::move(params.callback)
              .Run(params.guid, download::DownloadParams::ACCEPTED);
        });

    list_p3a_ = std::make_unique<AdBlockListP3A>(&local_state_);
    download_manager_ = std::make_unique<AdBlockSubscriptionDownloadManager>(
        &download_service_, base::SequencedTaskRunner::GetCurrentDefault());
    service_manager_ = std::make_unique<AdBlockSubscriptionServiceManager>(
        &local_state_, &filters_provider_manager_,
        base::BindOnce(
            [](AdBlockSubscriptionDownloadManager* download_manager,
               base::OnceCallback<void(AdBlockSubscriptionDownloadManager*)>
                   callback) { std::move(callback).Run(download_manager); },
            download_manager_.get()),
        temp_dir_.GetPath().AppendASCII("profile"), list_p3a_.get());
    download_client_ =
        std::make_unique<AdBlockSubscriptionDownloadClient>(base::BindRepeating(
            [](AdBlockSubscriptionServiceManager* manager) { return manager; },
            service_manager_.get()));

    // Observe only what happens after the lists were loaded at startup.
    filters_provider_manager_.AddObserver(&rebuilds_);
  }

  void TearDown() override {
    filters_provider_manager_.RemoveObserver(&rebuilds_);
  }

  // Returns the downloads that were started since the last call.
  std::vector<Download> TakeDownloads() {
    return std::exchange(downloads_, {});
  }

  std::vector<Download> StartScheduledUpdate() {
    task_environment_.FastForwardBy(base::Minutes(1));
    return TakeDownloads();
  }

  Download RefreshFromUI(const GURL& url) {
    service_manager_->RefreshSubscription(url, /*from_ui=*/true);
    auto downloads = TakeDownloads();
    CHECK_EQ(downloads.size(), 1u);
    return downloads[0];
  }

  void Succeed(const Download& download) {
    const base::FilePath file = temp_dir_.GetPath().AppendASCII(download.guid);
    ASSERT_TRUE(base::WriteFile(file, "||ads.test^"));
    download_client_->OnDownloadSucceeded(
        download.guid,
        download::CompletionInfo(
            file, /*bytes_downloaded=*/11, {download.url},
            net::HttpResponseHeaders::TryToCreate(
                "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\n\r\n")));
    // Lets the download manager move the file.
    task_environment_.FastForwardBy(base::TimeDelta());
    ASSERT_FALSE(base::PathExists(file));
  }

  void Fail(const Download& download) {
    download_client_->OnDownloadFailed(
        download.guid, download::CompletionInfo(),
        download::Client::FailureReason::NETWORK);
  }

  base::Time GetLastUpdate(const GURL& url) {
    for (const SubscriptionInfo& info : service_manager_->GetSubscriptions()) {
      if (info.subscription_url == url) {
        return info.last_successful_update_attempt;
      }
    }
    return base::Time();
  }

  const GURL kListA{"https://a.test/list.txt"};
  const GURL kListB{"https://b.test/list.txt"};
  const GURL kListC{"https://c.test/list.txt"};

  content::BrowserTaskEnvironment task_environment_{
      base::test::TaskEnvironment::TimeSource::MOCK_TIME};
  const base::Time kLastUpdate = base::Time::Now() - base::Days(30);
  base::ScopedTempDir temp_dir_;
  TestingPrefServiceSimple local_state_;
  std::vector<Download> downloads_;
  testing::NiceMock<download::test::MockDownloadService> download_service_;
  AdBlockFiltersProviderManager filters_provider_manager_{
      /*use_dat_cache=*/false};
  RebuildCounter rebuilds_;
  std::unique_ptr<AdBlockListP3A> list_p3a_;
  std::unique_ptr<AdBlockSubscriptionDownloadManager> download_manager_;
  std::unique_ptr<AdBlockSubscriptionServiceManager> service_manager_;
  std::unique_ptr<AdBlockSubscriptionDownloadClient> download_client_;
};

TEST_F(AdBlockSubscriptionServiceManagerTest, ScheduledUpdateRebuildsOnce) {
  const auto downloads = StartScheduledUpdate();
  ASSERT_EQ(downloads.size(), 3u);

  for (const Download& download : downloads) {
    Succeed(download);
  }
  EXPECT_EQ(rebuilds_.count, 0);

  task_environment_.FastForwardBy(kApplyListsDelay);
  EXPECT_EQ(rebuilds_.count, 1);

  // Nothing is left to apply later.
  task_environment_.FastForwardBy(base::Minutes(5));
  EXPECT_EQ(rebuilds_.count, 1);
}

TEST_F(AdBlockSubscriptionServiceManagerTest,
       SlowDownloadsDoNotHoldBackOtherLists) {
  const auto downloads = StartScheduledUpdate();
  ASSERT_EQ(downloads.size(), 3u);

  Succeed(downloads[0]);
  task_environment_.FastForwardBy(kApplyListsDelay - base::Seconds(1));
  Succeed(downloads[1]);
  EXPECT_EQ(rebuilds_.count, 0);

  // The delay counts from the first list and is not extended by the second.
  task_environment_.FastForwardBy(base::Seconds(1));
  EXPECT_EQ(rebuilds_.count, 1);

  Succeed(downloads[2]);
  EXPECT_EQ(rebuilds_.count, 1);
  task_environment_.FastForwardBy(kApplyListsDelay);
  EXPECT_EQ(rebuilds_.count, 2);
}

// Downloads that wait for a network are started again by every hourly check.
TEST_F(AdBlockSubscriptionServiceManagerTest,
       OverlappingScheduledUpdatesRebuildOnce) {
  auto downloads = StartScheduledUpdate();
  task_environment_.FastForwardBy(base::Hours(2));
  for (Download& download : TakeDownloads()) {
    downloads.push_back(std::move(download));
  }
  ASSERT_EQ(downloads.size(), 9u);

  for (const Download& download : downloads) {
    Succeed(download);
  }
  task_environment_.FastForwardBy(base::Minutes(5));
  EXPECT_EQ(rebuilds_.count, 1);
}

TEST_F(AdBlockSubscriptionServiceManagerTest, FailedDownloadsDoNotRebuild) {
  for (const Download& download : StartScheduledUpdate()) {
    Fail(download);
  }
  task_environment_.FastForwardBy(base::Minutes(5));
  EXPECT_EQ(rebuilds_.count, 0);
}

TEST_F(AdBlockSubscriptionServiceManagerTest,
       ManualRefreshAppliesImmediatelyDuringScheduledUpdate) {
  const auto scheduled = StartScheduledUpdate();
  ASSERT_EQ(scheduled.size(), 3u);

  // The same list is still being downloaded by the scheduled update.
  Succeed(RefreshFromUI(scheduled[0].url));
  EXPECT_EQ(rebuilds_.count, 1);
}

TEST_F(AdBlockSubscriptionServiceManagerTest,
       ManualRefreshAlsoAppliesWaitingLists) {
  const auto scheduled = StartScheduledUpdate();
  ASSERT_EQ(scheduled.size(), 3u);
  Succeed(scheduled[0]);
  EXPECT_EQ(rebuilds_.count, 0);

  Succeed(RefreshFromUI(scheduled[1].url));
  EXPECT_EQ(rebuilds_.count, 1);

  // The rebuild included the waiting list, so it is not applied again.
  task_environment_.FastForwardBy(base::Minutes(5));
  EXPECT_EQ(rebuilds_.count, 1);
}

TEST_F(AdBlockSubscriptionServiceManagerTest, DeletedListIsNotApplied) {
  const auto downloads = StartScheduledUpdate();
  ASSERT_EQ(downloads.size(), 3u);
  Succeed(downloads[0]);

  service_manager_->DeleteSubscription(downloads[0].url);
  // Removing a list always rebuilds the engine.
  EXPECT_EQ(rebuilds_.count, 1);

  task_environment_.FastForwardBy(base::Minutes(5));
  EXPECT_EQ(rebuilds_.count, 1);
  EXPECT_EQ(service_manager_->GetSubscriptions().size(), 2u);
}

TEST_F(AdBlockSubscriptionServiceManagerTest,
       ListAddedAgainIsNotUpdatedBeforeItsDownload) {
  const auto downloads = StartScheduledUpdate();
  ASSERT_EQ(downloads.size(), 3u);
  const GURL url = downloads[0].url;
  Succeed(downloads[0]);

  // Deleting the list also deletes the downloaded file.
  service_manager_->DeleteSubscription(url);
  service_manager_->CreateSubscription(url);
  task_environment_.FastForwardBy(kApplyListsDelay);
  EXPECT_EQ(GetLastUpdate(url), base::Time());
}

// If the browser quits before the lists are applied, the cached engine does not
// contain them. They must still be due after a restart.
TEST_F(AdBlockSubscriptionServiceManagerTest, ListIsDueUntilItIsApplied) {
  const auto downloads = StartScheduledUpdate();
  ASSERT_EQ(downloads.size(), 3u);

  Succeed(downloads[0]);
  EXPECT_EQ(GetLastUpdate(downloads[0].url), kLastUpdate);

  task_environment_.FastForwardBy(kApplyListsDelay);
  EXPECT_EQ(GetLastUpdate(downloads[0].url), base::Time::Now());
  EXPECT_EQ(GetLastUpdate(downloads[1].url), kLastUpdate);
}

}  // namespace brave_shields
