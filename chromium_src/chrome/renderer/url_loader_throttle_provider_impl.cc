/* Copyright (c) 2024 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "chrome/renderer/url_loader_throttle_provider_impl.h"

#include <memory>
#include <utility>

#include "base/feature_list.h"
#include "base/memory/scoped_refptr.h"
#include "base/task/sequenced_task_runner.h"
#include "brave/components/body_sniffer/body_sniffer_throttle.h"
#include "brave/components/brave_search/renderer/backup_results_url_loader_throttle.h"
#include "brave/components/brave_shields/content/renderer/ad_block_replace_body_handler.h"
#include "brave/components/brave_shields/core/common/features.h"
#include "brave/components/tor/buildflags/buildflags.h"
#include "brave/renderer/brave_content_renderer_client.h"
#include "services/network/public/cpp/resource_request.h"
#include "third_party/blink/public/common/loader/resource_type_util.h"
#include "third_party/blink/public/web/web_local_frame.h"

#if BUILDFLAG(ENABLE_TOR)
#include "brave/components/tor/common/onion_domain_throttle.h"
#endif

namespace {

std::unique_ptr<blink::URLLoaderThrottle> MaybeCreateOnionDomainThrottle(
    BraveContentRendererClient* brave_content_renderer_client) {
#if BUILDFLAG(ENABLE_TOR)
  return tor::OnionDomainThrottle::MaybeCreateThrottle(
      brave_content_renderer_client->IsOnionAllowed());
#else
  return nullptr;
#endif
}

// Documents are rewritten when the navigation commits, see
// WebNavigationBodyLoader::FillNavigationParamsResponseAndBodyLoader().
std::unique_ptr<blink::URLLoaderThrottle> MaybeCreateAdBlockReplaceThrottle(
    bool is_frame_resource,
    scoped_refptr<base::SequencedTaskRunner> main_thread_task_runner) {
  if (is_frame_resource ||
      !base::FeatureList::IsEnabled(
          brave_shields::features::kBraveAdblockReplaceRules)) {
    return nullptr;
  }
  auto throttle = std::make_unique<body_sniffer::BodySnifferThrottle>(
      base::SequencedTaskRunner::GetCurrentDefault());
  throttle->AddHandler(
      std::make_unique<brave_shields::AdBlockReplaceBodyHandler>(
          std::move(main_thread_task_runner)));
  return throttle;
}
}  // namespace

#define IsRequestDestinationFrame                                          \
  IsRequestDestinationFrame(request.destination);                          \
  auto* brave_client = static_cast<BraveContentRendererClient*>(           \
      chrome_content_renderer_client_);                                    \
  if (auto onion_domain_throttle =                                         \
          MaybeCreateOnionDomainThrottle(brave_client)) {                  \
    throttles.emplace_back(std::move(onion_domain_throttle));              \
  }                                                                        \
  if (brave_client->IsBackupResultsProcess()) {                            \
    throttles.emplace_back(                                                \
        std::make_unique<brave_search::BackupResultsURLLoaderThrottle>()); \
  }                                                                        \
  if (auto ad_block_replace_throttle = MaybeCreateAdBlockReplaceThrottle(  \
          is_frame_resource, main_thread_task_runner_)) {                  \
    throttles.emplace_back(std::move(ad_block_replace_throttle));          \
  }                                                                        \
  blink::IsRequestDestinationFrame

#include <chrome/renderer/url_loader_throttle_provider_impl.cc>

#undef IsRequestDestinationFrame
