/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/misc_metrics/renderer/web3_metrics_render_frame_observer.h"

#include <utility>

#include "base/check.h"
#include "base/functional/bind.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/strcat.h"
#include "brave/components/safe_builtins/renderer/safe_builtins_helpers.h"
#include "components/grit/brave_components_resources.h"
#include "content/public/renderer/render_frame.h"
#include "gin/function_template.h"
#include "third_party/blink/public/platform/browser_interface_broker_proxy.h"
#include "third_party/blink/public/platform/scheduler/web_agent_group_scheduler.h"
#include "third_party/blink/public/web/web_document.h"
#include "third_party/blink/public/web/web_local_frame.h"
#include "ui/base/resource/resource_bundle.h"
#include "url/origin.h"
#include "url/url_constants.h"
#include "v8/include/v8-context.h"
#include "v8/include/v8-exception.h"
#include "v8/include/v8-function.h"
#include "v8/include/v8-isolate.h"

namespace misc_metrics {

Web3MetricsRenderFrameObserver::Web3MetricsRenderFrameObserver(
    content::RenderFrame* render_frame,
    std::unique_ptr<Delegate> delegate)
    : RenderFrameObserver(render_frame),
      delegate_(std::move(delegate)),
      install_proxy_script_(base::StrCat(
          {"(",
           ui::ResourceBundle::GetSharedInstance().LoadDataResourceString(
               IDR_MISC_METRICS_WEB3_INSTALL_PROXY_JS),
           ")"})) {}

Web3MetricsRenderFrameObserver::~Web3MetricsRenderFrameObserver() = default;

// Matches BraveWalletRenderFrameObserver::CanCreateProviders(), so the proxy
// goes only where the wallet's providers can. Third-party and opaque-origin
// frames aren't counted, even when they use a provider that the page or
// another wallet extension assigns.
bool Web3MetricsRenderFrameObserver::CanInjectProxy() {
  if (!delegate_->IsWeb3Enabled()) {
    return false;
  }

  auto* web_frame = render_frame()->GetWebFrame();

  // Checks the committed document's origin. Rejects opaque origins, which
  // includes sandboxed frames without allow-same-origin.
  const url::Origin origin = web_frame->GetDocument().GetSecurityOrigin();
  if (origin.opaque() || (origin.scheme() != url::kHttpsScheme &&
                          origin.scheme() != url::kHttpScheme)) {
    return false;
  }

  if (!web_frame->GetDocument().IsSecureContext()) {
    return false;
  }

  // Scripts can't be executed on provisional frames.
  if (web_frame->IsProvisional()) {
    return false;
  }

  // Not injected into third-party iframes.
  if (!render_frame()->IsMainFrame() &&
      web_frame->IsCrossOriginToOutermostMainFrame()) {
    return false;
  }

  return true;
}

void Web3MetricsRenderFrameObserver::DidClearWindowObject() {
  if (!CanInjectProxy()) {
    return;
  }

  CHECK(render_frame());
  auto* web_frame = render_frame()->GetWebFrame();
  v8::Isolate* isolate = web_frame->GetAgentGroupScheduler()->Isolate();
  v8::HandleScope handle_scope(isolate);
  v8::Local<v8::Context> context = web_frame->MainWorldScriptContext();
  if (context.IsEmpty()) {
    return;
  }
  v8::Context::Scope context_scope(context);

  // The install can run page script: the safe builtins setup and the installer
  // read globals such as `Array`, which the page can already have replaced
  // with getters (a window reused from the initial empty document keeps them).
  // A microtask queued by that script could remove the frame and delete
  // |this|, so microtasks wait until the install is done.
  // MicrotasksScope::kDoNotRunMicrotasks wouldn't hold them: it doesn't block a
  // checkpoint.
  v8::Isolate::SuppressMicrotaskExecutionScope suppress_microtasks(
      isolate, context->GetMicrotaskQueue());

  // The suppression scope raises V8's call depth, so V8 doesn't clear an
  // exception thrown by the install, which page script can cause, when the
  // call returns. Catch it, so Blink's commit code doesn't continue with it
  // pending, and so it stays out of the page's console and window.onerror.
  v8::TryCatch try_catch(isolate);

  // Page script run by the install can still remove the frame synchronously,
  // deleting |this|, so take the WeakPtr before running any.
  base::WeakPtr<Web3MetricsRenderFrameObserver> weak_this =
      weak_ptr_factory_.GetWeakPtr();

  // Load the installer function in a safe-builtins closure.
  v8::Local<v8::Value> installer_value;
  if (!brave::LoadScriptWithSafeBuiltins(web_frame, install_proxy_script_)
           .ToLocal(&installer_value) ||
      !installer_value->IsFunction()) {
    return;
  }

  // The frame is gone, and |this| with it.
  if (!weak_this) {
    return;
  }

  // Native callback that JS will invoke when a proxied method is called.
  v8::Local<v8::Function> callback =
      gin::CreateFunctionTemplate(
          isolate,
          base::BindRepeating(&Web3MetricsRenderFrameObserver::OnWeb3Called,
                              weak_this))
          ->GetFunction(context)
          .ToLocalChecked();

  // The installer runs page script too, so |this| mustn't be used after it.
  v8::Local<v8::Value> args[] = {callback};
  std::ignore = web_frame->CallFunctionEvenIfScriptDisabled(
      installer_value.As<v8::Function>(), context->Global(), std::size(args),
      args);
}

void Web3MetricsRenderFrameObserver::OnWeb3Called() {
  GetWeb3Metrics().RecordDappVisit();
}

mojom::Web3Metrics& Web3MetricsRenderFrameObserver::GetWeb3Metrics() {
  CHECK(render_frame());
  if (!web3_metrics_.is_bound()) {
    render_frame()->GetBrowserInterfaceBroker().GetInterface(
        web3_metrics_.BindNewPipeAndPassReceiver());
  }
  return *web3_metrics_.get();
}

void Web3MetricsRenderFrameObserver::OnDestruct() {
  delete this;
}

}  // namespace misc_metrics
