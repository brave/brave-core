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
#include "base/metrics/field_trial_params.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/single_thread_task_runner.h"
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
#include "third_party/blink/public/platform/task_type.h"
#include "third_party/blink/public/web/web_document.h"
#include "third_party/blink/public/web/web_local_frame.h"

namespace brave_shields {

namespace {

void CheckInBrowser(const blink::LocalFrameToken& frame_token,
                    const std::optional<blink::DocumentToken>& document_token,
                    mojo::Remote<mojom::ContentHashChecker>& checker,
                    ContentHashBodyHandler::CheckRequest request,
                    ContentHashBodyHandler::ResultCallback callback) {
  // Bind only after the size check. Don't retain a frame pointer across the
  // download or ask a new document's broker about the old document's script.
  if (document_token) {
    auto* frame = blink::WebLocalFrame::FromFrameToken(frame_token);
    const auto document = frame ? frame->GetDocument() : blink::WebDocument();
    if (document.IsNull() || document.Token() != *document_token) {
      // Resume asynchronously outside Transform, as for a disconnected broker.
      base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE,
          base::BindOnce(std::move(callback), mojom::ContentHashAction::kAllow,
                         std::optional<std::string>()));
      return;
    }
    frame->GetBrowserInterfaceBroker().GetInterface(
        checker.BindNewPipeAndPassReceiver());
  }
  // If the browser drops the call (e.g. navigation away), let the script run.
  checker->CheckScript(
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

  mojo::Remote<mojom::ContentHashChecker> checker;
  std::optional<blink::DocumentToken> document_token;
  const auto document = web_frame->GetDocument();
  if (document.IsNull()) {
    // Without a document identity, preserve the original eager binding.
    render_frame->GetBrowserInterfaceBroker().GetInterface(
        checker.BindNewPipeAndPassReceiver());
  } else {
    document_token = document.Token();
  }

  const auto& feature = features::kBraveAdblockContentHashBlocking;
  const bool measure = base::GetFieldTrialParamByFeatureAsBool(
      feature, "measure_delivery", false);
  const bool network_queue = measure && base::GetFieldTrialParamByFeatureAsBool(
                                            feature, "network_queue", false);
  auto runner = base::SequencedTaskRunner::GetCurrentDefault();
  if (network_queue) {
    runner = web_frame->GetTaskRunner(blink::TaskType::kNetworkingUnfreezable);
  }
  auto throttle = std::make_unique<body_sniffer::BodySnifferThrottle>(runner);
  if (measure) {
    throttle->SetDeliveryOptions(
        {.prefill =
             base::GetFieldTrialParamByFeatureAsBool(feature, "prefill", false),
         .network_queue = network_queue,
         .pipe_kib =
             base::GetFieldTrialParamByFeatureAsInt(feature, "pipe_kib", 0),
         .selective = base::GetFieldTrialParamByFeatureAsBool(
             feature, "selective", false)});
  }
  throttle->AddHandler(std::make_unique<ContentHashBodyHandler>(
      throttle->GetWeakPtr(),
      base::BindRepeating(&CheckInBrowser, local_frame_token.value(),
                          document_token, base::OwnedRef(std::move(checker))),
      max_size, &BraveRenderThreadObserver::ContentHashMayMatchSize,
      "Brave.Shields.ContentHash",
      &BraveRenderThreadObserver::ContentHashMayMatchPrefix));
  return throttle;
}

}  // namespace brave_shields
