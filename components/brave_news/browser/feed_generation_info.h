// Copyright (c) 2024 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_BRAVE_NEWS_BROWSER_FEED_GENERATION_INFO_H_
#define BRAVE_COMPONENTS_BRAVE_NEWS_BROWSER_FEED_GENERATION_INFO_H_

#include <optional>
#include <string>
#include <vector>

#include "base/containers/span.h"
#include "base/memory/raw_span.h"
#include "brave/components/brave_news/browser/feed_fetcher.h"
#include "brave/components/brave_news/browser/feed_sampling.h"
#include "brave/components/brave_news/browser/publishers_controller.h"
#include "brave/components/brave_news/browser/signal_calculator.h"
#include "brave/components/brave_news/browser/topics_fetcher.h"
#include "brave/components/brave_news/common/brave_news.mojom-forward.h"
#include "brave/components/brave_news/common/subscriptions_snapshot.h"

namespace brave_news {

class FeedGenerationInfo {
 public:
  FeedGenerationInfo(const SubscriptionsSnapshot& subscriptions,
                     const std::string& locale,
                     const FeedItems& feed_items,
                     const Publishers& publishers,
                     const Signals& signals,
                     const std::vector<std::string>& suggested_publisher_ids,
                     const TopicsResult& topics);

  FeedGenerationInfo(const FeedGenerationInfo&) = delete;
  FeedGenerationInfo& operator=(const FeedGenerationInfo&) = delete;
  FeedGenerationInfo(FeedGenerationInfo&&);
  FeedGenerationInfo& operator=(FeedGenerationInfo&&);
  ~FeedGenerationInfo();

  const ArticleInfos& GetArticleInfos();

  // Picks an article and removes it from the list of available articles.
  mojom::FeedItemMetadataPtr PickAndConsume(PickArticles picker);

  const SubscriptionsSnapshot& subscriptions() { return subscriptions_; }
  const std::string locale() { return locale_; }
  const Publishers& publishers() { return publishers_; }

  // Returns a pointer to the set of raw feed_items
  FeedItems& raw_feed_items() { return feed_items_; }

  // A modifiable span of the available topics.
  base::span<TopicAndArticles> topics() { return topics_; }

  // A modifiable span
  base::span<std::string> suggested_publisher_ids() {
    return suggested_publisher_ids_;
  }

 private:
  SubscriptionsSnapshot subscriptions_;

  std::string locale_;
  Publishers publishers_;

  FeedItems feed_items_;

  std::vector<std::string> suggested_publisher_ids_;

  Signals signals_;

  TopicsResult topics_;

  std::optional<ArticleInfos> article_infos_;
};

ArticleInfos GetArticleInfosForTesting(const std::string& locale,
                                       const FeedItems& feed_items,
                                       const Publishers& publishers,
                                       const Signals& signals);

}  // namespace brave_news

#endif  // BRAVE_COMPONENTS_BRAVE_NEWS_BROWSER_FEED_GENERATION_INFO_H_
