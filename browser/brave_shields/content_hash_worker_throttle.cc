/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/brave_shields/content_hash_worker_throttle.h"

#include <optional>
#include <string>
#include <utility>

#include "base/feature_list.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/task/bind_post_task.h"
#include "base/task/single_thread_task_runner.h"
#include "brave/browser/brave_browser_process.h"
#include "brave/components/body_sniffer/body_sniffer_throttle.h"
#include "brave/components/brave_shields/content/browser/content_hash_checker.h"
#include "brave/components/brave_shields/content/common/content_hash_body_handler.h"
#include "brave/components/brave_shields/core/browser/brave_shields_utils.h"
#include "brave/components/brave_shields/core/browser/content_hash_list.h"
#include "brave/components/brave_shields/core/common/features.h"
#include "chrome/browser/content_settings/cookie_settings_factory.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "components/content_settings/core/browser/cookie_settings.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/browser_thread.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/mojom/fetch_api.mojom-shared.h"
#include "third_party/blink/public/common/loader/url_loader_throttle.h"
#include "url/gurl.h"

namespace brave_shields {

namespace {

std::optional<ContentHashResourceKind> GetWorkerKind(
    network::mojom::RequestDestination destination) {
  switch (destination) {
    case network::mojom::RequestDestination::kServiceWorker:
      return ContentHashResourceKind::kServiceWorker;
    case network::mojom::RequestDestination::kWorker:
    case network::mojom::RequestDestination::kSharedWorker:
      return ContentHashResourceKind::kWorker;
    default:
      return std::nullopt;
  }
}

void OnChecked(GURL url,
               ContentHashBodyHandler::ResultCallback callback,
               ContentHashChecker::Result result) {
  // TODO(CARB): count in Shields. There's no frame to attribute it to.
  std::optional<std::string> replacement;
  if (result.action == mojom::ContentHashAction::kReplace) {
    replacement = std::move(result.replacement);
  }
  VLOG(1) << "CARB: worker " << url << " -> " << result.action;
  std::move(callback).Run(result.action, replacement);
}

void Check(ContentHashChecker* checker,
           const ContentHashChecker::Request& context,
           ContentHashBodyHandler::CheckRequest body,
           ContentHashBodyHandler::ResultCallback callback) {
  ContentHashChecker::Request request = context;
  request.url = body.url;
  request.sha256 = body.sha256;
  request.size = body.size;
  // The handler is mid-Transform(); don't complete it re-entrantly.
  checker->Check(
      request,
      base::BindOnce(&OnChecked, body.url,
                     base::BindPostTaskToCurrentDefault(std::move(callback))));
}

}  // namespace

std::unique_ptr<blink::URLLoaderThrottle> MaybeCreateContentHashWorkerThrottle(
    const network::ResourceRequest& request,
    content::BrowserContext* browser_context) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  if (!base::FeatureList::IsEnabled(
          features::kBraveAdblockContentHashBlocking) ||
      !base::FeatureList::IsEnabled(
          features::kBraveAdblockContentHashWorkers)) {
    return nullptr;
  }
  const std::optional<ContentHashResourceKind> kind =
      GetWorkerKind(request.destination);
  if (!kind || !request.url.SchemeIsHTTPOrHTTPS() || !browser_context) {
    return nullptr;
  }
  const uint64_t max_size = ContentHashList::GetInstance()->max_size();
  if (max_size == 0) {
    VLOG(1) << "CARB: skip worker " << request.url << ": list not loaded";
    return nullptr;
  }
  // Set by the browser for worker script fetches.
  if (!request.trusted_params ||
      !request.trusted_params->isolation_info.top_frame_origin() ||
      !request.request_initiator) {
    VLOG(1) << "CARB: skip worker " << request.url << ": no top-level site";
    return nullptr;
  }

  ContentHashChecker::Request context;
  context.top_frame_url =
      request.trusted_params->isolation_info.top_frame_origin()->GetURL();
  context.initiator = *request.request_initiator;
  context.kind = *kind;

  Profile* profile = Profile::FromBrowserContext(browser_context);
  HostContentSettingsMap* settings_map =
      HostContentSettingsMapFactory::GetForProfile(profile);
  scoped_refptr<content_settings::CookieSettings> cookie_settings =
      CookieSettingsFactory::GetForProfile(profile);
  if (!IsContentHashBlockingEnabled(settings_map, cookie_settings.get(),
                                    context.top_frame_url)) {
    VLOG(1) << "CARB: skip worker " << request.url << ": off for "
            << context.top_frame_url;
    return nullptr;
  }

  auto checker = std::make_unique<ContentHashChecker>(
      g_brave_browser_process->ad_block_service(),
      ContentHashList::GetInstance(), settings_map, std::move(cookie_settings));
  auto throttle = std::make_unique<body_sniffer::BodySnifferThrottle>(
      base::SingleThreadTaskRunner::GetCurrentDefault());
  throttle->AddHandler(std::make_unique<ContentHashBodyHandler>(
      throttle->GetWeakPtr(),
      base::BindRepeating(&Check, base::Owned(std::move(checker)),
                          std::move(context)),
      max_size,
      [](uint64_t size) {
        return ContentHashList::GetInstance()->MayMatchSize(size);
      },
      "Brave.Shields.ContentHash.Worker"));
  return throttle;
}

}  // namespace brave_shields
