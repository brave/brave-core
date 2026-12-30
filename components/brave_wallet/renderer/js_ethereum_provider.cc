/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/renderer/js_ethereum_provider.h"

#include <iterator>
#include <limits>
#include <tuple>
#include <utility>

#include "base/base64.h"
#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/uuid.h"
#include "brave/components/brave_wallet/common/brave_wallet_response_helpers.h"
#include "brave/components/brave_wallet/common/hex_utils.h"
#include "brave/components/brave_wallet/common/web3_provider_constants.h"
#include "brave/components/brave_wallet/renderer/resource_helper.h"
#include "brave/components/brave_wallet/renderer/v8_helper.h"
#include "brave/components/brave_wallet/resources/grit/brave_wallet_script_generated.h"
#include "components/grit/brave_components_resources.h"
#include "components/grit/brave_components_strings.h"
#include "content/public/common/isolated_world_ids.h"
#include "gin/converter.h"
#include "gin/object_template_builder.h"
#include "third_party/blink/public/platform/browser_interface_broker_proxy.h"
#include "third_party/blink/public/platform/scheduler/web_agent_group_scheduler.h"
#include "third_party/blink/public/platform/web_string.h"
#include "third_party/blink/public/web/web_local_frame.h"
#include "third_party/blink/public/web/web_script_source.h"
#include "ui/base/l10n/l10n_util.h"
#include "v8/include/cppgc/allocation.h"
#include "v8/include/v8-context.h"
#include "v8/include/v8-cppgc.h"
#include "v8/include/v8-function.h"
#include "v8/include/v8-microtask-queue.h"
#include "v8/include/v8-object.h"
#include "v8/include/v8-primitive.h"

namespace brave_wallet {

namespace {

constexpr char kRequestKey[] = "braveEthereumRequest";
constexpr char kUpdateKey[] = "braveEthereumUpdate";

constexpr char kEthereumChainChangedEvent[] = "chainChanged";
constexpr char kEthereumAccountsChangedEvent[] = "accountsChanged";
constexpr char kEthereumMessageEvent[] = "message";

constexpr size_t kMaxMessageSize = 16 * 1024 * 1024;
constexpr size_t kMaxPendingRequests = 1000;

// Runs in the isolated world, where only Brave's scripts run. Requests are
// only taken from messages that the window posted to itself: other frames
// can't make them.
constexpr char kIsolatedWorldScript[] = R"((function (provider) {
  'use strict'
  const kRequestPrefix = '{"braveEthereumRequest":'
  window.addEventListener('message', (event) => {
    const data = event.data
    if (event.source === window && typeof data === 'string' &&
        data.startsWith(kRequestPrefix)) {
      provider.onMessage(data)
    }
  }, true)
}))";

base::Value GetInvalidParamsError() {
  return GetProviderErrorDictionary(
      mojom::ProviderError::kInvalidParams,
      l10n_util::GetStringUTF8(IDS_WALLET_INVALID_PARAMETERS));
}

}  // namespace

JSEthereumProvider::JSEthereumProvider(content::RenderFrame* render_frame,
                                       int32_t isolated_world_id)
    : RenderFrameObserver(render_frame),
      isolated_world_id_(isolated_world_id),
      channel_(base::Uuid::GenerateRandomV4().AsLowercaseString()) {
  // So that chainId and isConnected() are set as early as possible. The connect
  // event is only emitted once the document has loaded.
  if (EnsureConnected()) {
    ethereum_provider_->GetChainId(base::BindOnce(
        &JSEthereumProvider::OnInitialChainId, weak_ptr_factory_.GetWeakPtr()));
  }
}

JSEthereumProvider::~JSEthereumProvider() = default;

void JSEthereumProvider::Cleanup() {
  // No longer need that provider object. Reset mojo connection, clean bound v8
  // references, stop tracking the render frame.

  receiver_.reset();
  ethereum_provider_.reset();
  pending_requests_.clear();
  weak_ptr_factory_.InvalidateWeakPtrs();
  Dispose();
}

void JSEthereumProvider::OnDestruct() {
  Cleanup();
}

void JSEthereumProvider::WillReleaseScriptContext(v8::Local<v8::Context>,
                                                  int32_t world_id) {
  if (world_id != content::ISOLATED_WORLD_ID_GLOBAL &&
      world_id != isolated_world_id_) {
    return;
  }

  Cleanup();
}

void JSEthereumProvider::DidDispatchDOMContentLoadedEvent() {
  if (!EnsureConnected()) {
    return;
  }

  ethereum_provider_->GetChainId(base::BindOnce(
      &JSEthereumProvider::OnGetChainId, weak_ptr_factory_.GetWeakPtr()));
}

void JSEthereumProvider::DidFinishLoad() {
  base::DictValue update;
  update.Set("kind", "announce");
  PostUpdate(std::move(update));
}

bool JSEthereumProvider::EnsureConnected() {
  if (!render_frame()) {
    return false;
  }

  if (!ethereum_provider_.is_bound()) {
    render_frame()->GetBrowserInterfaceBroker().GetInterface(
        ethereum_provider_.BindNewPipeAndPassReceiver());
    ethereum_provider_->Init(receiver_.BindNewPipeAndPassRemote());
  }

  return ethereum_provider_.is_bound();
}

// static
void JSEthereumProvider::Install(
    bool install_ethereum_provider,
    bool allow_overwrite_window_ethereum_provider,
    int32_t isolated_world_id,
    base::WeakPtr<content::RenderFrame> weak_render_frame) {
  // An earlier installer may have removed the frame.
  if (!weak_render_frame) {
    return;
  }
  blink::WebLocalFrame* web_frame = weak_render_frame->GetWebFrame();
  v8::Isolate* isolate = web_frame->GetAgentGroupScheduler()->Isolate();
  v8::HandleScope handle_scope(isolate);
  v8::Local<v8::Context> context = web_frame->MainWorldScriptContext();
  if (context.IsEmpty()) {
    return;
  }

  v8::MicrotasksScope microtasks(isolate, context->GetMicrotaskQueue(),
                                 v8::MicrotasksScope::kDoNotRunMicrotasks);
  v8::Context::Scope context_scope(context);

  // Page script mustn't run while installing: it could remove the frame. A
  // property operation that would run it fails instead.
  {
    ScopedDisallowPageScript no_page_script(isolate);
    v8::Local<v8::Object> global = context->Global();
    v8::Local<v8::Value> value;
    if (!global->Get(context, gin::StringToV8(isolate, "braveEthereum"))
             .ToLocal(&value) ||
        !value->IsUndefined()) {
      return;
    }
    if (install_ethereum_provider &&
        !global->Get(context, gin::StringToV8(isolate, "ethereum"))
             .ToLocal(&value)) {
      return;
    }
  }

  // Evaluates to the facade's entry point without running it. Fails if the
  // frame can't run scripts.
  v8::Local<v8::Value> facade;
  if (!ExecuteScript(
           weak_render_frame,
           base::StrCat(
               {"(function (braveEthereumConfig) {\n",
                LoadDataResource(
                    IDR_BRAVE_WALLET_SCRIPT_ETHEREUM_PROVIDER_MAIN_WORLD_SCRIPT_BUNDLE_JS),
                "\n})"}))
           .ToLocal(&facade) ||
      !facade->IsFunction() || !weak_render_frame) {
    return;
  }

  JSEthereumProvider* provider =
      cppgc::MakeGarbageCollected<JSEthereumProvider>(
          isolate->GetCppHeap()->GetAllocationHandle(), weak_render_frame.get(),
          isolated_world_id);
  if (!provider->StartListening() || !weak_render_frame) {
    return;
  }

  v8::Local<v8::Value> args[] = {
      provider->CreateFacadeConfig(context, install_ethereum_provider,
                                   allow_overwrite_window_ethereum_provider)};
  std::ignore = web_frame->ExecuteMethodAndReturnValue(
      facade.As<v8::Function>(), context->Global(), std::size(args), args);
}

bool JSEthereumProvider::StartListening() {
  blink::WebLocalFrame* web_frame = render_frame()->GetWebFrame();
  v8::Isolate* isolate = web_frame->GetAgentGroupScheduler()->Isolate();
  v8::HandleScope handle_scope(isolate);
  v8::Local<v8::Value> start =
      web_frame->ExecuteScriptInIsolatedWorldAndReturnValue(
          isolated_world_id_,
          blink::WebScriptSource(
              blink::WebString::FromUtf8(kIsolatedWorldScript)),
          blink::BackForwardCacheAware::kAllow);
  if (start.IsEmpty() || !start->IsFunction()) {
    return false;
  }

  v8::Local<v8::Context> context =
      web_frame->GetScriptContextFromWorldId(isolate, isolated_world_id_);
  v8::Context::Scope context_scope(context);
  v8::MicrotasksScope microtasks(isolate, context->GetMicrotaskQueue(),
                                 v8::MicrotasksScope::kDoNotRunMicrotasks);
  v8::Local<v8::Object> wrapper;
  if (!GetWrapper(isolate).ToLocal(&wrapper)) {
    return false;
  }
  v8::Local<v8::Value> args[] = {wrapper};
  return !web_frame
              ->CallFunctionEvenIfScriptDisabled(start.As<v8::Function>(),
                                                 v8::Undefined(isolate),
                                                 std::size(args), args)
              .IsEmpty();
}

v8::Local<v8::Object> JSEthereumProvider::CreateFacadeConfig(
    v8::Local<v8::Context> context,
    bool install_ethereum_provider,
    bool allow_overwrite_window_ethereum_provider) {
  v8::Isolate* isolate = v8::Isolate::GetCurrent();
  const std::string icon = base::StrCat(
      {"data:image/png;base64,",
       base::Base64Encode(LoadDataResource(IDR_BRAVE_WALLET_PROVIDER_ICON))});
  v8::Local<v8::Name> names[] = {gin::StringToV8(isolate, "channel"),
                                 gin::StringToV8(isolate, "installEthereum"),
                                 gin::StringToV8(isolate, "allowOverwrite"),
                                 gin::StringToV8(isolate, "uuid"),
                                 gin::StringToV8(isolate, "name"),
                                 gin::StringToV8(isolate, "icon")};
  v8::Local<v8::Value> values[] = {
      gin::StringToV8(isolate, channel_),
      v8::Boolean::New(isolate, install_ethereum_provider),
      v8::Boolean::New(isolate, allow_overwrite_window_ethereum_provider),
      gin::StringToV8(isolate,
                      base::Uuid::GenerateRandomV4().AsLowercaseString()),
      gin::StringToV8(
          isolate, l10n_util::GetStringUTF8(IDS_WALLET_EIP6963_PROVIDER_NAME)),
      gin::StringToV8(isolate, icon)};
  return v8::Object::New(isolate, v8::Null(isolate), names, values,
                         std::size(names));
}

gin::ObjectTemplateBuilder JSEthereumProvider::GetObjectTemplateBuilder(
    v8::Isolate* isolate) {
  return gin::Wrappable<JSEthereumProvider>::GetObjectTemplateBuilder(isolate)
      .SetMethod<&JSEthereumProvider::OnMessage>("onMessage");
}

const gin::WrapperInfo* JSEthereumProvider::wrapper_info() const {
  return &kWrapperInfo;
}

void JSEthereumProvider::OnMessage(const std::string& message) {
  if (message.size() > kMaxMessageSize) {
    return;
  }
  std::optional<base::DictValue> envelope = base::JSONReader::ReadDict(
      message, base::JSON_PARSE_RFC | base::JSON_REPLACE_INVALID_CHARACTERS);
  if (!envelope || envelope->size() != 1) {
    return;
  }
  base::DictValue* request = envelope->FindDict(kRequestKey);
  if (!request) {
    return;
  }
  std::optional<std::string_view> channel = request->FindStr("channel");
  std::optional<int> id = request->FindInt("id");
  std::optional<std::string_view> op = request->FindStr("op");
  base::ListValue* args = request->FindList("args");
  if (!channel || *channel != channel_ || !id || *id <= 0 || !op || !args ||
      pending_requests_.contains(*id)) {
    return;
  }
  if (pending_requests_.size() >= kMaxPendingRequests) {
    SendResponse(
        *id, false,
        GetProviderErrorDictionary(
            mojom::ProviderError::kLimitExceeded,
            l10n_util::GetStringUTF8(IDS_WALLET_REQUEST_PROCESSING_ERROR)));
    return;
  }
  HandleRequest(*id, *op, std::move(*args));
}

void JSEthereumProvider::HandleRequest(int id,
                                       std::string_view op,
                                       base::ListValue args) {
  if (!EnsureConnected()) {
    return;
  }

  auto on_response = base::BindOnce(&JSEthereumProvider::OnResponse,
                                    weak_ptr_factory_.GetWeakPtr(), id);
  if (op == "request" && args.size() == 1) {
    ethereum_provider_->Request(std::move(args[0]), std::move(on_response));
  } else if (op == "enable" && args.empty()) {
    ethereum_provider_->Enable(std::move(on_response));
  } else if (op == "send" && args.size() == 2 && args[0].is_string() &&
             args[1].is_list()) {
    ethereum_provider_->Send(args[0].GetString(), std::move(args[1].GetList()),
                             std::move(on_response));
  } else if (op == "sendAsync" && args.size() == 1) {
    ethereum_provider_->SendAsync(std::move(args[0]), std::move(on_response));
  } else if (op == "isUnlocked" && args.empty()) {
    ethereum_provider_->IsLocked(base::BindOnce(
        &JSEthereumProvider::OnIsLocked, weak_ptr_factory_.GetWeakPtr(), id));
  } else {
    SendResponse(id, false, GetInvalidParamsError());
    return;
  }
  pending_requests_.insert(id);
}

void JSEthereumProvider::OnResponse(
    int id,
    mojom::EthereumProviderResponsePtr response) {
  pending_requests_.erase(id);
  if (response->update_bind_js_properties &&
      first_allowed_account_ != response->first_allowed_account) {
    first_allowed_account_ = response->first_allowed_account;
    ++state_revision_;
  }
  SendResponse(id, !response->reject, std::move(response->formed_response));
}

void JSEthereumProvider::OnIsLocked(int id, bool locked) {
  pending_requests_.erase(id);
  SendResponse(id, true, base::Value(!locked));
}

void JSEthereumProvider::OnInitialChainId(const std::string& chain_id) {
  if (!chain_id_changed_) {
    chain_id_ = chain_id;
  }
  is_connected_ = true;
  ++state_revision_;
  base::DictValue update;
  update.Set("kind", "state");
  PostUpdate(std::move(update));
}

void JSEthereumProvider::OnGetChainId(const std::string& chain_id) {
  if (!chain_id_changed_) {
    chain_id_ = chain_id;
  }
  is_connected_ = true;
  ++state_revision_;

  base::DictValue event_args;
  event_args.Set("chainId", chain_id_);
  SendEvent(kConnectEvent, base::Value(std::move(event_args)));
}

void JSEthereumProvider::ChainChangedEvent(const std::string& chain_id) {
  if (chain_id_ == chain_id) {
    return;
  }

  chain_id_ = chain_id;
  chain_id_changed_ = true;
  ++state_revision_;
  SendEvent(kEthereumChainChangedEvent, base::Value(chain_id));
}

void JSEthereumProvider::AccountsChangedEvent(
    const std::vector<std::string>& accounts) {
  base::ListValue event_args;
  for (const std::string& account : accounts) {
    event_args.Append(account);
  }
  first_allowed_account_ = accounts.empty() ? std::string() : accounts[0];
  ++state_revision_;
  SendEvent(kEthereumAccountsChangedEvent, base::Value(std::move(event_args)));
}

void JSEthereumProvider::MessageEvent(const std::string& subscription_id,
                                      base::Value result) {
  base::DictValue event_args;
  base::DictValue data;
  data.Set("subscription", subscription_id);
  data.Set("result", std::move(result));
  event_args.Set("type", "eth_subscription");
  event_args.Set("data", std::move(data));
  SendEvent(kEthereumMessageEvent, base::Value(std::move(event_args)));
}

void JSEthereumProvider::SendResponse(int id,
                                      bool success,
                                      base::Value result) {
  auto make_update = [id](bool success, base::Value result) {
    base::DictValue update;
    update.Set("kind", "response");
    update.Set("id", id);
    update.Set("success", success);
    update.Set("result", std::move(result));
    return update;
  };
  // The request mustn't be left pending if the result can't be serialized.
  if (!PostUpdate(make_update(success, std::move(result)))) {
    PostUpdate(make_update(
        false, GetProviderErrorDictionary(
                   mojom::ProviderError::kInternalError,
                   l10n_util::GetStringUTF8(IDS_WALLET_INTERNAL_ERROR))));
  }
}

void JSEthereumProvider::SendEvent(std::string_view name, base::Value args) {
  base::DictValue update;
  update.Set("kind", "event");
  update.Set("name", name);
  update.Set("args", std::move(args));
  PostUpdate(std::move(update));
}

// Posts from the isolated world, where the page can't change postMessage().
// The facade receives it asynchronously, so no page script runs here.
bool JSEthereumProvider::PostUpdate(base::DictValue update) {
  if (!render_frame()) {
    return false;
  }
  blink::WebLocalFrame* web_frame = render_frame()->GetWebFrame();
  if (web_frame->IsProvisional()) {
    return false;
  }

  update.Set("channel", channel_);
  update.Set("state", GetState());
  base::DictValue envelope;
  envelope.Set(kUpdateKey, std::move(update));
  std::optional<std::string> message = base::WriteJson(envelope);
  if (!message) {
    return false;
  }

  v8::Isolate* isolate = web_frame->GetAgentGroupScheduler()->Isolate();
  v8::HandleScope handle_scope(isolate);
  v8::Local<v8::Context> context =
      web_frame->GetScriptContextFromWorldId(isolate, isolated_world_id_);
  v8::Context::Scope context_scope(context);
  v8::MicrotasksScope microtasks(isolate, context->GetMicrotaskQueue(),
                                 v8::MicrotasksScope::kDoNotRunMicrotasks);
  v8::Local<v8::Value> post_message;
  if (!GetProperty(context, context->Global(), "postMessage")
           .ToLocal(&post_message) ||
      !post_message->IsFunction()) {
    return false;
  }
  v8::Local<v8::Value> args[] = {gin::StringToV8(isolate, *message),
                                 gin::StringToV8(isolate, "/")};
  return !web_frame
              ->CallFunctionEvenIfScriptDisabled(
                  post_message.As<v8::Function>(), context->Global(),
                  std::size(args), args)
              .IsEmpty();
}

base::DictValue JSEthereumProvider::GetState() const {
  std::optional<std::string> network_version = GetNetworkVersion();
  base::DictValue state;
  state.Set("revision", state_revision_);
  state.Set("chainId", chain_id_);
  state.Set("networkVersion",
            network_version ? base::Value(*network_version) : base::Value());
  // Note this is not the selected account, but the first connected account
  // that was given permissions.
  state.Set("selectedAddress", first_allowed_account_.empty()
                                   ? base::Value()
                                   : base::Value(first_allowed_account_));
  state.Set("connected", is_connected_);
  return state;
}

std::optional<std::string> JSEthereumProvider::GetNetworkVersion() const {
  // We have no easy way to convert a uin256 to a decimal number string yet
  // and this is a deprecated property so it's not very important.
  // So we only include it when the chain ID is <= uint64_t max value.
  uint256_t chain_id_uint256;
  if (HexValueToUint256(chain_id_, &chain_id_uint256) &&
      chain_id_uint256 <= (uint256_t)std::numeric_limits<uint64_t>::max()) {
    return base::NumberToString(static_cast<uint64_t>(chain_id_uint256));
  }
  return std::nullopt;
}

}  // namespace brave_wallet
