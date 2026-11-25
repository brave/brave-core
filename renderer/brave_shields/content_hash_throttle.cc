/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/renderer/brave_shields/content_hash_throttle.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/feature_list.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/task/sequenced_task_runner.h"
#include "brave/components/body_sniffer/body_sniffer_throttle.h"
#include "brave/components/brave_shields/content/common/content_hash_body_handler.h"
#include "brave/components/brave_shields/core/common/content_hash_checker.mojom.h"
#include "brave/components/brave_shields/core/common/features.h"
#include "brave/components/content_settings/renderer/brave_content_settings_agent_impl.h"
#include "brave/renderer/brave_render_thread_observer.h"
#include "content/public/renderer/render_frame.h"
#include "content/public/renderer/render_thread.h"
#include "mojo/public/cpp/bindings/callback_helpers.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "services/network/public/cpp/resource_request.h"
#include "third_party/blink/public/common/loader/url_loader_throttle.h"
#include "third_party/blink/public/platform/browser_interface_broker_proxy.h"
#include "third_party/blink/public/web/web_local_frame.h"

namespace brave_shields {

namespace {

void CheckInBrowser(mojo::Remote<mojom::ContentHashChecker>* checker,
                    ContentHashBodyHandler::CheckRequest request,
                    ContentHashBodyHandler::ResultCallback callback) {
  // If the browser drops the call (e.g. navigation away), let the script run.
  (*checker)->CheckScript(
      request.url,
      std::vector<uint8_t>(request.sha256.begin(), request.sha256.end()),
      request.size, request.devtools_request_id,
      mojo::WrapCallbackWithDefaultInvokeIfNotRun(
          std::move(callback), mojom::ContentHashAction::kAllow,
          std::optional<std::string>()));
}

}  // namespace

std::unique_ptr<blink::URLLoaderThrottle> MaybeCreateContentHashThrottle(
    base::optional_ref<const blink::LocalFrameToken> local_frame_token,
    const network::ResourceRequest& request) {
  if (!base::FeatureList::IsEnabled(
          features::kBraveAdblockContentHashBlocking) ||
      request.destination != network::mojom::RequestDestination::kScript ||
      !local_frame_token.has_value() ||
      !content::RenderThread::IsMainThread()) {
    return nullptr;
  }

  const uint64_t max_size =
      BraveRenderThreadObserver::GetDynamicParams().content_hash_list_max_size;
  if (max_size == 0) {
    VLOG(1) << "CARB: skip " << request.url << ": list not loaded";
    return nullptr;
  }

  auto* web_frame =
      blink::WebLocalFrame::FromFrameToken(local_frame_token.value());
  auto* render_frame =
      web_frame ? content::RenderFrame::FromWebFrame(web_frame) : nullptr;
  if (!render_frame) {
    return nullptr;
  }
  auto* agent = static_cast<content_settings::BraveContentSettingsAgentImpl*>(
      content_settings::ContentSettingsAgentImpl::Get(render_frame));
  if (!agent || !agent->shields_settings() ||
      !agent->shields_settings()->content_hash_blocking_enabled) {
    VLOG(1) << "CARB: skip " << request.url << ": off for this frame";
    return nullptr;
  }

  auto checker = std::make_unique<mojo::Remote<mojom::ContentHashChecker>>();
  render_frame->GetBrowserInterfaceBroker().GetInterface(
      checker->BindNewPipeAndPassReceiver());

  auto throttle = std::make_unique<body_sniffer::BodySnifferThrottle>(
      base::SequencedTaskRunner::GetCurrentDefault());
  throttle->AddHandler(std::make_unique<ContentHashBodyHandler>(
      throttle->GetWeakPtr(),
      base::BindRepeating(&CheckInBrowser, base::Owned(std::move(checker))),
      max_size, "Brave.Shields.ContentHash"));
  return throttle;
}

}  // namespace brave_shields
