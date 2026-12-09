// Copyright (c) 2024 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/brave_news/browser/feed_generation_info.h"

#include <algorithm>
#include <numeric>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "base/check.h"
#include "base/check_op.h"
#include "base/containers/map_util.h"
#include "brave/components/brave_news/browser/feed_sampling.h"
#include "brave/components/brave_news/browser/publishers_controller.h"
#include "brave/components/brave_news/browser/signal_calculator.h"
#include "brave/components/brave_news/common/brave_news.mojom.h"
#include "brave/components/brave_news/common/features.h"
#include "brave/components/brave_news/common/subscriptions_snapshot.h"
#include "third_party/abseil-cpp/absl/container/flat_hash_set.h"

namespace brave_news {

namespace {

double GetSubscribedWeight(const mojom::FeedItemMetadataPtr& article,
                           const std::vector<mojom::Signal*>& signals) {
  return std::accumulate(
      signals.begin(), signals.end(), 0.0, [](double prev, const auto* signal) {
        return prev + signal->subscribed_weight / signal->article_count;
      });
}

double GetPopRecency(const mojom::FeedItemMetadataPtr& article) {
  const double pop_recency_half_life_in_hours =
      features::kBraveNewsPopScoreHalfLife.Get();

  auto& publish_time = article->publish_time;

  double popularity = std::min(article->pop_score, 100.0) / 100.0 +
                      features::kBraveNewsPopScoreMin.Get();
  double multiplier = publish_time > base::Time::Now() - base::Hours(5) ? 2 : 1;
  auto dt = base::Time::Now() - publish_time;

  return multiplier * popularity *
         pow(0.5, dt.InHours() / pop_recency_half_life_in_hours);
}

// Gets all relevant signals for an article.
// **Note:** Importantly, this function returns the Signal from the publisher
// first, and |GetArticleWeight| depends on this to determine whether the
// Publisher has been visited.
std::vector<mojom::Signal*> GetSignals(
    const std::string& locale,
    const mojom::FeedItemMetadataPtr& article,
    const Publishers& publishers,
    const Signals& signals) {
  std::vector<mojom::Signal*> result;
  auto* signal = base::FindOrNull(signals, article->publisher_id);
  if (signal) {
    result.push_back(signal->get());
  }

  auto* publisher = base::FindPtrOrNull(publishers, article->publisher_id);
  if (!publisher) {
    return result;
  }

  for (const auto& locale_info : publisher->locales) {
    if (locale_info->locale != locale) {
      continue;
    }
    for (const auto& channel : locale_info->channels) {
      auto* signal_match = base::FindOrNull(signals, channel);
      if (!signal_match) {
        continue;
      }
      result.push_back(signal_match->get());
    }
  }
  return result;
}

ArticleMetadata GetArticleMetadata(const mojom::FeedItemMetadataPtr& article,
                                   const std::vector<mojom::Signal*>& signals) {
  // We should have at least one |Signal| from the |Publisher| for this source.
  CHECK(!signals.empty());

  const auto subscribed_weight = GetSubscribedWeight(article, signals);
  const double source_visits_min = features::kBraveNewsSourceVisitsMin.Get();
  const double source_visits_projected =
      source_visits_min + signals.at(0)->visit_weight * (1 - source_visits_min);
  const auto pop_recency = GetPopRecency(article);

  ArticleMetadata metadata;
  metadata.weighting =
      (source_visits_projected + subscribed_weight) * pop_recency;
  metadata.visited = signals.at(0)->visit_weight != 0;
  metadata.subscribed = subscribed_weight != 0;
  return metadata;
}

ArticleInfos GetArticleInfos(const std::string& locale,
                             const FeedItems& feed_items,
                             const Publishers& publishers,
                             const Signals& signals) {
  ArticleInfos articles;
  absl::flat_hash_set<std::string> seen_articles;

  for (const auto& item : feed_items) {
    if (item.is_null()) {
      continue;
    }
    if (item->is_article()) {
      // Because we download feeds from multiple locales, it's possible there
      // will be duplicate articles, which we should filter out.
      if (seen_articles.contains(item->get_article()->data->url.spec())) {
        continue;
      }
      auto& article = item->get_article();

      seen_articles.insert(article->data->url.spec());

      auto article_signals =
          GetSignals(locale, article->data, publishers, signals);

      // If we don't have any signals for this article, or the source this
      // article comes from has been disabled then filter it out.
      if (article_signals.empty() ||
          std::ranges::any_of(article_signals, [](const auto* signal) {
            return signal->disabled;
          })) {
        continue;
      }

      auto meta = GetArticleMetadata(article->data, article_signals);

      articles.push_back(std::tuple(article->data->Clone(), std::move(meta)));
    }
  }

  return articles;
}

}  // namespace

FeedGenerationInfo::FeedGenerationInfo(
    const SubscriptionsSnapshot& subscriptions,
    const std::string& locale,
    const FeedItems& feed_items,
    const Publishers& publishers,
    const Signals& signals,
    const std::vector<std::string>& suggested_publisher_ids,
    const TopicsResult& topics)
    : subscriptions_(subscriptions),
      locale_(locale),
      suggested_publisher_ids_(suggested_publisher_ids) {
  this->feed_items_.reserve(feed_items.size());
  for (const auto& item : feed_items) {
    this->feed_items_.push_back(item->Clone());
  }

  this->publishers_.reserve(publishers.size());
  for (const auto& [id, publisher] : publishers) {
    this->publishers_[id] = publisher.Clone();
  }

  this->signals_.reserve(signals.size());
  for (const auto& [id, signal] : signals) {
    this->signals_[id] = signal->Clone();
  }

  this->topics_.reserve(topics.size());
  for (const auto& topic : topics) {
    std::vector<api::topics::TopicArticle> articles;
    articles.reserve(topic.second.size());
    for (const auto& article : topic.second) {
      articles.push_back(article.Clone());
    }
    this->topics_.emplace_back(topic.first.Clone(), std::move(articles));
  }
}

FeedGenerationInfo::FeedGenerationInfo(FeedGenerationInfo&&) = default;
FeedGenerationInfo& FeedGenerationInfo::operator=(FeedGenerationInfo&&) =
    default;
FeedGenerationInfo::~FeedGenerationInfo() = default;

const ArticleInfos& FeedGenerationInfo::GetArticleInfos() {
  if (!article_infos_) {
    article_infos_ = brave_news::GetArticleInfos(locale_, feed_items_,
                                                 publishers_, signals_);
  }
  return article_infos_.value();
}

mojom::FeedItemMetadataPtr FeedGenerationInfo::PickAndConsume(
    PickArticles picker) {
  CHECK(article_infos_.has_value());
  auto& articles = article_infos_.value();

  auto maybe_index = picker(article_infos_.value());
  // There won't be an index if there were no eligible articles.
  if (!maybe_index.has_value()) {
    return nullptr;
  }

  auto index = maybe_index.value();
  CHECK_LT(index, articles.size());

  auto article = std::move(std::get<0>(articles[index]));
  articles.erase(articles.begin() + index);

  return article;
}

ArticleInfos GetArticleInfosForTesting(const std::string& locale,  // IN-TEST
                                       const FeedItems& feed_items,
                                       const Publishers& publishers,
                                       const Signals& signals) {
  return GetArticleInfos(locale, feed_items, publishers, signals);
}

}  // namespace brave_news
