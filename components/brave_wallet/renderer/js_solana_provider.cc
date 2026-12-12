/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/renderer/js_solana_provider.h"

#include <optional>
#include <tuple>
#include <utility>

#include "base/check.h"
#include "base/containers/to_vector.h"
#include "base/notreached.h"
#include "base/types/expected_macros.h"
#include "brave/components/brave_wallet/common/brave_wallet_constants.h"
#include "brave/components/brave_wallet/common/brave_wallet_response_helpers.h"
#include "brave/components/brave_wallet/common/encoding_utils.h"
#include "brave/components/brave_wallet/common/solana_utils.h"
#include "brave/components/brave_wallet/common/web3_provider_constants.h"
#include "brave/components/brave_wallet/renderer/resource_helper.h"
#include "brave/components/brave_wallet/renderer/v8_helper.h"
#include "brave/components/brave_wallet/resources/grit/brave_wallet_script_generated.h"
#include "components/grit/brave_components_resources.h"
#include "components/grit/brave_components_strings.h"
#include "content/public/common/isolated_world_ids.h"
#include "content/public/renderer/v8_value_converter.h"
#include "gin/converter.h"
#include "gin/object_template_builder.h"
#include "third_party/blink/public/platform/browser_interface_broker_proxy.h"
#include "third_party/blink/public/platform/scheduler/web_agent_group_scheduler.h"
#include "third_party/blink/public/platform/web_string.h"
#include "third_party/blink/public/web/web_console_message.h"
#include "third_party/blink/public/web/web_local_frame.h"
#include "ui/base/l10n/l10n_util.h"
#include "v8/include/cppgc/allocation.h"
#include "v8/include/v8-cppgc.h"
#include "v8/include/v8-microtask-queue.h"
#include "v8/include/v8-proxy.h"
#include "v8/include/v8-typed-array.h"

namespace brave_wallet {

namespace {

constexpr char kBraveSolana[] = "braveSolana";
constexpr char kPublicKeyModule[] = "PublicKey";
constexpr char kTransactionModule[] = "Transaction";
constexpr char kVersionedTransactionModule[] = "VersionedTransaction";
constexpr char kTransactionFrom[] = "from";
constexpr char kEmit[] = "emit";
constexpr char kPublicKey[] = "publicKey";
constexpr char kSerializeMessage[] = "serializeMessage";
constexpr char kMessage[] = "message";
constexpr char kSerialize[] = "serialize";
constexpr char kDeserialize[] = "deserialize";
constexpr char kStaticAccountKeys[] = "staticAccountKeys";
constexpr char kSolana[] = "solana";
constexpr char kSignature[] = "signature";
constexpr char kSignatures[] = "signatures";
constexpr char kToString[] = "toString";
constexpr char kWalletStandardOnDemandScript[] = R"((function () {
  window.addEventListener('wallet-standard:app-ready', (e) => {
    window.braveSolana.walletStandardInit()
  })
})())";
constexpr char kSolanaProxyHandlerScript[] = R"((function() {
  const handler = {
    get: (target, property, receiver) => {
      const value = target[property];
      if (typeof value === 'function' &&
          (property === 'connect' || property === 'disconnect' ||
           property === 'signAndSendTransaction' ||
           property === 'signMessage' || property === 'request' ||
           property === 'signTransaction' ||
           property === 'signAllTransactions' ||
           property === 'walletStandardInit')) {
        return new Proxy(value, {
          apply: (targetFunc, thisArg, args) => {
            return targetFunc.call(target, ...args);
          }
        });
      }
      return value;
    }
  };
  return handler;
})())";

constexpr char kSolanaAccountChangedEvent[] = "accountChanged";

}  // namespace

JSSolanaProvider::JSSolanaProvider(content::RenderFrame* render_frame)
    : RenderFrameObserver(render_frame),
      v8_value_converter_(content::V8ValueConverter::Create()) {
  EnsureConnected();
}

JSSolanaProvider::~JSSolanaProvider() = default;

// static
void JSSolanaProvider::Install(
    bool allow_overwrite_window_solana,
    base::WeakPtr<content::RenderFrame> weak_render_frame) {
  // An earlier installer may have removed the frame.
  if (!weak_render_frame) {
    return;
  }
  v8::Isolate* isolate =
      weak_render_frame->GetWebFrame()->GetAgentGroupScheduler()->Isolate();
  v8::HandleScope handle_scope(isolate);
  v8::Local<v8::Context> context =
      weak_render_frame->GetWebFrame()->MainWorldScriptContext();
  if (context.IsEmpty()) {
    return;
  }
  v8::MicrotasksScope microtasks(isolate, context->GetMicrotaskQueue(),
                                 v8::MicrotasksScope::kDoNotRunMicrotasks);
  v8::Context::Scope context_scope(context);

  // Page script mustn't run while installing: it could remove the frame. A
  // property operation that would run it fails instead.
  v8::Local<v8::Object> global = context->Global();
  {
    ScopedDisallowPageScript no_page_script(isolate);

    // check window.braveSolana existence
    v8::Local<v8::Value> brave_solana_value;
    if (!global->Get(context, gin::StringToV8(isolate, kBraveSolana))
             .ToLocal(&brave_solana_value) ||
        !brave_solana_value->IsUndefined()) {
      return;
    }
  }

  // The provider observes the frame, so it must still exist.
  if (!weak_render_frame) {
    return;
  }
  // v8 will manage the lifetime of JSSolanaProvider
  JSSolanaProvider* provider = cppgc::MakeGarbageCollected<JSSolanaProvider>(
      isolate->GetCppHeap()->GetAllocationHandle(), weak_render_frame.get());
  v8::Local<v8::Object> provider_object =
      provider->GetWrapper(isolate).ToLocalChecked();

  // Create a proxy to the actual JSSolanaProvider object which will be
  // exposed via window.braveSolana and window.solana.
  v8::Local<v8::Value> solana_proxy_handler_val;
  if (!ExecuteScript(weak_render_frame, kSolanaProxyHandlerScript)
           .ToLocal(&solana_proxy_handler_val)) {
    return;
  }
  v8::Local<v8::Object> solana_proxy_handler_obj =
      solana_proxy_handler_val->ToObject(context).ToLocalChecked();
  v8::Local<v8::Proxy> solana_proxy;
  if (!v8::Proxy::New(context, provider_object, solana_proxy_handler_obj)
           .ToLocal(&solana_proxy)) {
    return;
  }

  {
    ScopedDisallowPageScript no_page_script(isolate);

    SetProviderNonWritable(context, global, solana_proxy,
                           gin::StringToV8(isolate, kBraveSolana), true);

    // window.solana will be removed in the future, we use window.braveSolana
    // mainly from now on and keep window.solana for compatibility.
    // CreateDataProperty() never calls a setter.
    if (!allow_overwrite_window_solana) {
      SetProviderNonWritable(context, global, solana_proxy,
                             gin::StringToV8(isolate, kSolana), true);
    } else if (global
                   ->CreateDataProperty(context,
                                        gin::StringToSymbol(isolate, kSolana),
                                        solana_proxy)
                   .IsNothing()) {
      return;
    }
  }

  // Non-function properties are readonly guaranteed by gin::Wrappable
  for (const std::string& method :
       {"connect", "disconnect", "signAndSendTransaction", "signMessage",
        "request", "signTransaction", "signAllTransactions",
        "walletStandardInit"}) {
    SetOwnPropertyWritable(context, provider_object,
                           gin::StringToV8(isolate, method), false);
  }

  ExecuteScript(weak_render_frame,
                LoadDataResource(
                    IDR_BRAVE_WALLET_SCRIPT_SOLANA_PROVIDER_SCRIPT_BUNDLE_JS));

  ExecuteScript(weak_render_frame, kWalletStandardOnDemandScript);
}

gin::ObjectTemplateBuilder JSSolanaProvider::GetObjectTemplateBuilder(
    v8::Isolate* isolate) {
  // Note: When adding a new method, you would need to update the list in
  // kSolanaProxyHandlerScript too otherwise the function call would fail.
  return gin::Wrappable<JSSolanaProvider>::GetObjectTemplateBuilder(isolate)
      .SetProperty<&JSSolanaProvider::GetIsPhantom>("isPhantom")
      .SetProperty<&JSSolanaProvider::GetIsBraveWallet>("isBraveWallet")
      .SetProperty<&JSSolanaProvider::GetIsConnected>("isConnected")
      .SetProperty<&JSSolanaProvider::GetPublicKey>("publicKey")
      .SetMethod<&JSSolanaProvider::Connect>("connect")
      .SetMethod<&JSSolanaProvider::Disconnect>("disconnect")
      .SetMethod<&JSSolanaProvider::SignAndSendTransaction>(
          "signAndSendTransaction")
      .SetMethod<&JSSolanaProvider::SignMessage>("signMessage")
      .SetMethod<&JSSolanaProvider::Request>("request")
      // Deprecated
      .SetMethod<&JSSolanaProvider::SignTransaction>("signTransaction")
      // Deprecated
      .SetMethod<&JSSolanaProvider::SignAllTransactions>("signAllTransactions")
      // Internal function used to load and initialize wallet-standard natively.
      // It only function once and further calls do nothing.
      .SetMethod<&JSSolanaProvider::WalletStandardInit>("walletStandardInit");
}

const gin::WrapperInfo* JSSolanaProvider::wrapper_info() const {
  return &kWrapperInfo;
}

void JSSolanaProvider::AccountChangedEvent(
    const std::optional<std::string>& account) {
  if (!render_frame()) {
    return;
  }
  v8::Isolate* isolate =
      render_frame()->GetWebFrame()->GetAgentGroupScheduler()->Isolate();
  v8::HandleScope handle_scope(isolate);
  v8::Local<v8::Context> context =
      render_frame()->GetWebFrame()->MainWorldScriptContext();
  std::vector<v8::Local<v8::Value>> args;
  if (!account) {
    // emits Null
    args.push_back(v8::Null(isolate));
  } else {
    // emits solanaWeb3.PublicKey
    v8::Local<v8::Value> v8_public_key = CreatePublicKey(context, *account);
    args.push_back(std::move(v8_public_key));
  }
  connected_account_address_ = account;
  FireEvent(kSolanaAccountChangedEvent, std::move(args));
}

void JSSolanaProvider::DisconnectEvent() {
  CHECK(render_frame());
  v8::Isolate* isolate =
      render_frame()->GetWebFrame()->GetAgentGroupScheduler()->Isolate();
  v8::HandleScope handle_scope(isolate);
  connected_account_address_ = std::nullopt;
  FireEvent(kDisconnectEvent, std::vector<v8::Local<v8::Value>>());
}

void JSSolanaProvider::Cleanup() {
  // No longer need that provider object. Reset mojo connection, clean bound v8
  // references, stop tracking the render frame.

  receiver_.reset();
  weak_ptr_factory_.InvalidateWeakPtrs();
  Dispose();
}

void JSSolanaProvider::OnDestruct() {
  Cleanup();
}

void JSSolanaProvider::WillReleaseScriptContext(v8::Local<v8::Context>,
                                                int32_t world_id) {
  if (world_id != content::ISOLATED_WORLD_ID_GLOBAL) {
    return;
  }
  Cleanup();
}

bool JSSolanaProvider::EnsureConnected() {
  if (!render_frame()) {
    return false;
  }
  if (!solana_provider_.is_bound()) {
    render_frame()->GetBrowserInterfaceBroker().GetInterface(
        solana_provider_.BindNewPipeAndPassReceiver());
    solana_provider_->Init(receiver_.BindNewPipeAndPassRemote());
  }

  return solana_provider_.is_bound();
}

bool JSSolanaProvider::GetIsPhantom(gin::Arguments* arguments) {
  return true;
}

bool JSSolanaProvider::GetIsBraveWallet(gin::Arguments* arguments) {
  return true;
}

bool JSSolanaProvider::GetIsConnected(gin::Arguments* arguments) {
  return connected_account_address_.has_value() &&
         !connected_account_address_->empty();
}

v8::Local<v8::Value> JSSolanaProvider::GetPublicKey(gin::Arguments* arguments) {
  v8::Isolate* isolate = arguments->isolate();
  v8::Local<v8::Context> context = isolate->GetCurrentContext();
  if (!connected_account_address_.has_value() ||
      connected_account_address_->empty()) {
    return v8::Null(isolate);
  }

  return CreatePublicKey(context, *connected_account_address_);
}

v8::Local<v8::Promise> JSSolanaProvider::Connect(gin::Arguments* arguments) {
  if (!EnsureConnected()) {
    return v8::Local<v8::Promise>();
  }

  v8::Isolate* isolate = arguments->isolate();
  v8::MaybeLocal<v8::Promise::Resolver> resolver =
      v8::Promise::Resolver::New(isolate->GetCurrentContext());
  if (resolver.IsEmpty()) {
    return v8::Local<v8::Promise>();
  }

  // Get base::Value arg to pass and ignore extra parameters
  std::optional<base::DictValue> arg = std::nullopt;
  v8::Local<v8::Value> v8_arg;
  if (arguments->Length() >= 1 && !arguments->GetNext(&v8_arg)) {
    arguments->ThrowTypeError(
        l10n_util::GetStringUTF8(IDS_WALLET_INVALID_PARAMETERS));
    return v8::Local<v8::Promise>();
  }
  if (!v8_arg.IsEmpty() && !v8_arg->IsNullOrUndefined()) {
    std::unique_ptr<base::Value> arg_value =
        v8_value_converter_->FromV8Value(v8_arg, isolate->GetCurrentContext());
    if (!arg_value || !arg_value->is_dict()) {
      arguments->ThrowTypeError(
          l10n_util::GetStringUTF8(IDS_WALLET_INVALID_PARAMETERS));
      return v8::Local<v8::Promise>();
    }
    arg = std::move(arg_value->GetDict());
  }

  auto global_context(
      v8::Global<v8::Context>(isolate, isolate->GetCurrentContext()));
  auto promise_resolver(
      v8::Global<v8::Promise::Resolver>(isolate, resolver.ToLocalChecked()));
  solana_provider_->Connect(
      std::move(arg),
      base::BindOnce(&JSSolanaProvider::OnConnect,
                     weak_ptr_factory_.GetWeakPtr(), std::move(global_context),
                     std::move(promise_resolver), isolate));

  return resolver.ToLocalChecked()->GetPromise();
}

v8::Local<v8::Promise> JSSolanaProvider::Disconnect(gin::Arguments* arguments) {
  if (!EnsureConnected()) {
    return v8::Local<v8::Promise>();
  }
  v8::Isolate* isolate = arguments->isolate();
  v8::MaybeLocal<v8::Promise::Resolver> resolver =
      v8::Promise::Resolver::New(isolate->GetCurrentContext());
  if (resolver.IsEmpty()) {
    return v8::Local<v8::Promise>();
  }

  solana_provider_->Disconnect();
  connected_account_address_ = std::nullopt;

  std::ignore = resolver.ToLocalChecked()->Resolve(isolate->GetCurrentContext(),
                                                   v8::Undefined(isolate));

  return resolver.ToLocalChecked()->GetPromise();
}

v8::Local<v8::Promise> JSSolanaProvider::SignAndSendTransaction(
    gin::Arguments* arguments) {
  if (!EnsureConnected()) {
    return v8::Local<v8::Promise>();
  }
  v8::Isolate* isolate = arguments->isolate();
  v8::MaybeLocal<v8::Promise::Resolver> resolver =
      v8::Promise::Resolver::New(isolate->GetCurrentContext());
  if (resolver.IsEmpty()) {
    return v8::Local<v8::Promise>();
  }
  v8::Local<v8::Value> transaction;
  if (arguments->Length() < 1 || !arguments->GetNext(&transaction)) {
    arguments->ThrowTypeError(
        l10n_util::GetStringUTF8(IDS_WALLET_INVALID_PARAMETERS));
    return v8::Local<v8::Promise>();
  }

  auto param = GetSignTransactionParam(transaction);
  if (!param.has_value()) {
    return HandleTransactionParamError(param.error(), arguments,
                                       resolver.ToLocalChecked());
  }

  std::optional<base::DictValue> send_options = std::nullopt;
  v8::Local<v8::Value> v8_send_options;
  if (arguments->Length() > 1 && !arguments->GetNext(&v8_send_options)) {
    arguments->ThrowTypeError(
        l10n_util::GetStringUTF8(IDS_WALLET_INVALID_PARAMETERS));
    return v8::Local<v8::Promise>();
  }
  if (!v8_send_options.IsEmpty() && !v8_send_options->IsNullOrUndefined()) {
    std::unique_ptr<base::Value> send_options_value =
        v8_value_converter_->FromV8Value(v8_send_options,
                                         isolate->GetCurrentContext());
    if (!send_options_value || !send_options_value->is_dict()) {
      arguments->ThrowTypeError(
          l10n_util::GetStringUTF8(IDS_WALLET_INVALID_PARAMETERS));
      return v8::Local<v8::Promise>();
    }
    send_options = std::move(send_options_value->GetDict());
  }

  auto global_context(
      v8::Global<v8::Context>(isolate, isolate->GetCurrentContext()));
  auto promise_resolver(
      v8::Global<v8::Promise::Resolver>(isolate, resolver.ToLocalChecked()));
  solana_provider_->SignAndSendTransaction(
      std::move(*param), std::move(send_options),
      base::BindOnce(&JSSolanaProvider::OnSignAndSendTransaction,
                     weak_ptr_factory_.GetWeakPtr(), std::move(global_context),
                     std::move(promise_resolver), isolate));

  return resolver.ToLocalChecked()->GetPromise();
}

v8::Local<v8::Promise> JSSolanaProvider::HandleTransactionParamError(
    TransactionParamError error,
    gin::Arguments* arguments,
    v8::Local<v8::Promise::Resolver> resolver) {
  if (error == TransactionParamError::kConversionFailed) {
    return RejectInvalidParams(arguments->isolate()->GetCurrentContext(),
                               resolver);
  }
  arguments->ThrowTypeError(
      l10n_util::GetStringUTF8(IDS_WALLET_INVALID_PARAMETERS));
  return {};
}

v8::Local<v8::Promise> JSSolanaProvider::RejectInvalidParams(
    v8::Local<v8::Context> context,
    v8::Local<v8::Promise::Resolver> resolver) {
  auto error = GetSolanaProviderErrorDictionary(
      mojom::SolanaProviderError::kInvalidParams,
      l10n_util::GetStringUTF8(IDS_WALLET_INVALID_PARAMETERS));
  std::ignore =
      resolver->Reject(context, v8_value_converter_->ToV8Value(error, context));
  return resolver->GetPromise();
}

v8::Local<v8::Promise> JSSolanaProvider::SignMessage(
    gin::Arguments* arguments) {
  if (!EnsureConnected()) {
    return v8::Local<v8::Promise>();
  }
  v8::Isolate* isolate = arguments->isolate();
  v8::MaybeLocal<v8::Promise::Resolver> resolver =
      v8::Promise::Resolver::New(isolate->GetCurrentContext());
  if (resolver.IsEmpty()) {
    return v8::Local<v8::Promise>();
  }
  v8::Local<v8::Value> message;
  if (arguments->Length() < 1 || !arguments->GetNext(&message)) {
    arguments->ThrowTypeError(
        l10n_util::GetStringUTF8(IDS_WALLET_INVALID_PARAMETERS));
    return v8::Local<v8::Promise>();
  }

  std::unique_ptr<base::Value> blob_msg =
      v8_value_converter_->FromV8Value(message, isolate->GetCurrentContext());
  if (!blob_msg) {
    return RejectInvalidParams(isolate->GetCurrentContext(),
                               resolver.ToLocalChecked());
  }
  if (!blob_msg->is_blob()) {
    arguments->ThrowTypeError(
        l10n_util::GetStringUTF8(IDS_WALLET_INVALID_PARAMETERS));
    return v8::Local<v8::Promise>();
  }

  std::optional<std::string> display_str = std::nullopt;
  v8::Local<v8::Value> display;
  if (arguments->GetNext(&display)) {
    std::unique_ptr<base::Value> display_value =
        v8_value_converter_->FromV8Value(display, isolate->GetCurrentContext());
    if (!display_value) {
      return RejectInvalidParams(isolate->GetCurrentContext(),
                                 resolver.ToLocalChecked());
    }
    if (display_value->is_string()) {
      display_str = display_value->GetString();
    }
  }

  auto global_context(
      v8::Global<v8::Context>(isolate, isolate->GetCurrentContext()));
  auto promise_resolver(
      v8::Global<v8::Promise::Resolver>(isolate, resolver.ToLocalChecked()));
  solana_provider_->SignMessage(
      base::ToVector(blob_msg->GetBlob()), display_str,
      base::BindOnce(&JSSolanaProvider::OnSignMessage,
                     weak_ptr_factory_.GetWeakPtr(), std::move(global_context),
                     std::move(promise_resolver), isolate));

  return resolver.ToLocalChecked()->GetPromise();
}

v8::Local<v8::Promise> JSSolanaProvider::Request(gin::Arguments* arguments) {
  if (!EnsureConnected()) {
    return v8::Local<v8::Promise>();
  }
  v8::Isolate* isolate = arguments->isolate();
  v8::MaybeLocal<v8::Promise::Resolver> resolver =
      v8::Promise::Resolver::New(isolate->GetCurrentContext());
  if (resolver.IsEmpty()) {
    return v8::Local<v8::Promise>();
  }
  v8::Local<v8::Value> arg;
  if (arguments->Length() < 1 || !arguments->GetNext(&arg)) {
    arguments->ThrowTypeError(
        l10n_util::GetStringUTF8(IDS_WALLET_INVALID_PARAMETERS));
    return v8::Local<v8::Promise>();
  }

  std::unique_ptr<base::Value> arg_value =
      v8_value_converter_->FromV8Value(arg, isolate->GetCurrentContext());
  if (!arg_value) {
    return RejectInvalidParams(isolate->GetCurrentContext(),
                               resolver.ToLocalChecked());
  }
  if (!arg_value->is_dict()) {
    arguments->ThrowTypeError(
        l10n_util::GetStringUTF8(IDS_WALLET_INVALID_PARAMETERS));
    return v8::Local<v8::Promise>();
  }
  // Passing method to OnRequest in case it needs special handling, ex. connect
  // which requires us to construct a solanaWeb3.PublicKey object which can only
  // be done on renderer side.
  auto& arg_dict = arg_value->GetDict();
  const std::string* method = arg_dict.FindString("method");
  if (!method) {
    arguments->ThrowTypeError(
        l10n_util::GetStringUTF8(IDS_WALLET_INVALID_PARAMETERS));
    return v8::Local<v8::Promise>();
  }

  auto global_context(
      v8::Global<v8::Context>(isolate, isolate->GetCurrentContext()));
  auto promise_resolver(
      v8::Global<v8::Promise::Resolver>(isolate, resolver.ToLocalChecked()));
  solana_provider_->Request(
      std::move(arg_dict),
      base::BindOnce(&JSSolanaProvider::OnRequest,
                     weak_ptr_factory_.GetWeakPtr(), std::move(global_context),
                     std::move(promise_resolver), isolate, *method));

  return resolver.ToLocalChecked()->GetPromise();
}

// Deprecated
v8::Local<v8::Promise> JSSolanaProvider::SignTransaction(
    gin::Arguments* arguments) {
  if (!EnsureConnected()) {
    return v8::Local<v8::Promise>();
  }
  v8::Isolate* isolate = arguments->isolate();
  v8::MaybeLocal<v8::Promise::Resolver> resolver =
      v8::Promise::Resolver::New(isolate->GetCurrentContext());
  if (resolver.IsEmpty()) {
    return v8::Local<v8::Promise>();
  }
  v8::Local<v8::Value> transaction;
  if (arguments->Length() < 1 || !arguments->GetNext(&transaction)) {
    arguments->ThrowTypeError(
        l10n_util::GetStringUTF8(IDS_WALLET_INVALID_PARAMETERS));
    return v8::Local<v8::Promise>();
  }

  auto param = GetSignTransactionParam(transaction);
  if (!param.has_value()) {
    return HandleTransactionParamError(param.error(), arguments,
                                       resolver.ToLocalChecked());
  }

  auto global_context(
      v8::Global<v8::Context>(isolate, isolate->GetCurrentContext()));
  auto promise_resolver(
      v8::Global<v8::Promise::Resolver>(isolate, resolver.ToLocalChecked()));
  solana_provider_->SignTransaction(
      std::move(*param),
      base::BindOnce(&JSSolanaProvider::OnSignTransaction,
                     weak_ptr_factory_.GetWeakPtr(), std::move(global_context),
                     std::move(promise_resolver), isolate));

  return resolver.ToLocalChecked()->GetPromise();
}

// Deprecated
v8::Local<v8::Promise> JSSolanaProvider::SignAllTransactions(
    gin::Arguments* arguments) {
  if (!EnsureConnected()) {
    return v8::Local<v8::Promise>();
  }
  v8::Isolate* isolate = arguments->isolate();
  v8::Local<v8::Context> context = isolate->GetCurrentContext();
  v8::MaybeLocal<v8::Promise::Resolver> resolver =
      v8::Promise::Resolver::New(isolate->GetCurrentContext());
  if (resolver.IsEmpty()) {
    return v8::Local<v8::Promise>();
  }
  v8::Local<v8::Value> transactions;
  if (arguments->Length() < 1 || !arguments->GetNext(&transactions) ||
      !transactions->IsArray()) {
    arguments->ThrowTypeError(
        l10n_util::GetStringUTF8(IDS_WALLET_INVALID_PARAMETERS));
    return v8::Local<v8::Promise>();
  }
  v8::Local<v8::Array> transactions_array = transactions.As<v8::Array>();
  uint32_t transactions_count = transactions_array->Length();
  std::vector<mojom::SolanaSignTransactionParamPtr> params;
  params.reserve(transactions_count);

  for (uint32_t i = 0; i < transactions_count; ++i) {
    auto param = GetSignTransactionParam(
        transactions_array->Get(context, i).ToLocalChecked());
    if (!param.has_value()) {
      return HandleTransactionParamError(param.error(), arguments,
                                         resolver.ToLocalChecked());
    }
    params.push_back(std::move(*param));
  }

  auto global_context(v8::Global<v8::Context>(isolate, context));
  auto promise_resolver(
      v8::Global<v8::Promise::Resolver>(isolate, resolver.ToLocalChecked()));
  solana_provider_->SignAllTransactions(
      std::move(params),
      base::BindOnce(&JSSolanaProvider::OnSignAllTransactions,
                     weak_ptr_factory_.GetWeakPtr(), std::move(global_context),
                     std::move(promise_resolver), isolate));

  return resolver.ToLocalChecked()->GetPromise();
}

void JSSolanaProvider::WalletStandardInit(gin::Arguments* arguments) {
  if (wallet_standard_loaded_) {
    render_frame()->GetWebFrame()->AddMessageToConsole(
        blink::WebConsoleMessage(blink::mojom::ConsoleMessageLevel::kWarning,
                                 "Wallet Standard has already been loaded."));
    return;
  }
  blink::WebLocalFrame* web_frame = render_frame()->GetWebFrame();
  std::string wallet_standard_module_str = base::StrCat(
      {"(function() {", LoadDataResource(IDR_BRAVE_WALLET_STANDARD_JS),
       "return walletStandardBrave; })()"});

  v8::Local<v8::Value> wallet_standard;
  if (!ExecuteScript(web_frame, wallet_standard_module_str)
           .ToLocal(&wallet_standard)) {
    return;
  }
  v8::Local<v8::Value> object;
  v8::Isolate* isolate = arguments->isolate();
  v8::Local<v8::Context> context = isolate->GetCurrentContext();
  if (!GetProperty(context, context->Global(), kBraveSolana).ToLocal(&object)) {
    return;
  }
  CallMethodOfObject(web_frame, wallet_standard, "initialize",
                     std::vector<v8::Local<v8::Value>>({object}));
  wallet_standard_loaded_ = true;
}

void JSSolanaProvider::FireEvent(
    const std::string& event,
    std::vector<v8::Local<v8::Value>>&& event_args) {
  if (!render_frame()) {
    return;
  }
  v8::Local<v8::Context> context =
      render_frame()->GetWebFrame()->MainWorldScriptContext();
  std::vector<v8::Local<v8::Value>> args;
  const base::Value event_value(event);
  args.push_back(v8_value_converter_->ToV8Value(event_value, context));
  args.insert(args.end(), event_args.begin(), event_args.end());
  CallMethodOfObject(render_frame()->GetWebFrame(), kBraveSolana, kEmit,
                     std::move(args));
}

void JSSolanaProvider::OnConnect(
    v8::Global<v8::Context> global_context,
    v8::Global<v8::Promise::Resolver> promise_resolver,
    v8::Isolate* isolate,
    mojom::SolanaProviderError error,
    const std::string& error_message,
    const std::string& public_key) {
  v8::HandleScope handle_scope(isolate);
  v8::Local<v8::Context> context = global_context.Get(isolate);
  v8::MicrotasksScope microtasks(isolate, context->GetMicrotaskQueue(),
                                 v8::MicrotasksScope::kDoNotRunMicrotasks);
  v8::Context::Scope context_scope(context);
  v8::Local<v8::Value> result;
  v8::Local<v8::Value> v8_public_key;
  if (error == mojom::SolanaProviderError::kSuccess) {
    connected_account_address_ = public_key;
    v8_public_key = CreatePublicKey(context, public_key);
    v8::Local<v8::Object> object = v8::Object::New(isolate);
    CHECK(CreateDataProperty(context, object, kPublicKey, v8_public_key)
              .ToChecked());
    result = object;

  } else {
    base::Value formed_response =
        GetSolanaProviderErrorDictionary(error, error_message);
    result = v8_value_converter_->ToV8Value(formed_response, context);
  }

  SendResponse(std::move(global_context), std::move(promise_resolver), isolate,
               result, error == mojom::SolanaProviderError::kSuccess);
  if (error == mojom::SolanaProviderError::kSuccess) {
    std::vector<v8::Local<v8::Value>> args;
    args.push_back(std::move(v8_public_key));
    FireEvent(kConnectEvent, std::move(args));
  }
}

void JSSolanaProvider::OnSignAndSendTransaction(
    v8::Global<v8::Context> global_context,
    v8::Global<v8::Promise::Resolver> promise_resolver,
    v8::Isolate* isolate,
    mojom::SolanaProviderError error,
    const std::string& error_message,
    base::DictValue result) {
  v8::HandleScope handle_scope(isolate);
  v8::Local<v8::Context> context = global_context.Get(isolate);
  v8::MicrotasksScope microtasks(isolate, context->GetMicrotaskQueue(),
                                 v8::MicrotasksScope::kDoNotRunMicrotasks);
  v8::Local<v8::Value> v8_result;
  if (error == mojom::SolanaProviderError::kSuccess) {
    base::Value value(std::move(result));
    v8_result = v8_value_converter_->ToV8Value(value, context);
  } else {
    base::Value formed_response =
        GetSolanaProviderErrorDictionary(error, error_message);
    v8_result = v8_value_converter_->ToV8Value(formed_response, context);
  }

  SendResponse(std::move(global_context), std::move(promise_resolver), isolate,
               v8_result, error == mojom::SolanaProviderError::kSuccess);
}

void JSSolanaProvider::OnSignMessage(
    v8::Global<v8::Context> global_context,
    v8::Global<v8::Promise::Resolver> promise_resolver,
    v8::Isolate* isolate,
    mojom::SolanaProviderError error,
    const std::string& error_message,
    base::DictValue result) {
  v8::HandleScope handle_scope(isolate);
  v8::Local<v8::Context> context = global_context.Get(isolate);
  v8::MicrotasksScope microtasks(isolate, context->GetMicrotaskQueue(),
                                 v8::MicrotasksScope::kDoNotRunMicrotasks);
  v8::Context::Scope context_scope(context);
  v8::Local<v8::Value> v8_result;
  if (error == mojom::SolanaProviderError::kSuccess) {
    const std::string* public_key = result.FindString(kPublicKey);
    const std::string* signature = result.FindString(kSignature);
    DCHECK(public_key && signature);
    v8::Local<v8::Value> v8_public_key = CreatePublicKey(context, *public_key);
    std::vector<uint8_t> signature_bytes(kSolanaSignatureSize);
    CHECK(Base58Decode(*signature, &signature_bytes, signature_bytes.size()));
    const base::Value signature_value(signature_bytes);
    v8::Local<v8::Value> v8_signature =
        v8_value_converter_->ToV8Value(signature_value, context);
    // From ArrayBuffer to Uint8Array
    v8_signature =
        v8::Uint8Array::New(v8::Local<v8::ArrayBuffer>::Cast(v8_signature), 0,
                            (kSolanaSignatureSize));

    v8::Local<v8::Object> object = v8::Object::New(isolate);
    CHECK(CreateDataProperty(context, object, kPublicKey, v8_public_key)
              .ToChecked());
    CHECK(CreateDataProperty(context, object, kSignature, v8_signature)
              .ToChecked());
    v8_result = object;
  } else {
    base::Value formed_response =
        GetSolanaProviderErrorDictionary(error, error_message);
    v8_result = v8_value_converter_->ToV8Value(formed_response, context);
  }

  SendResponse(std::move(global_context), std::move(promise_resolver), isolate,
               v8_result, error == mojom::SolanaProviderError::kSuccess);
}

void JSSolanaProvider::OnSignTransaction(
    v8::Global<v8::Context> global_context,
    v8::Global<v8::Promise::Resolver> promise_resolver,
    v8::Isolate* isolate,
    mojom::SolanaProviderError error,
    const std::string& error_message,
    const std::vector<uint8_t>& serialized_tx,
    mojom::SolanaMessageVersion version) {
  v8::HandleScope handle_scope(isolate);
  v8::Local<v8::Context> context = global_context.Get(isolate);
  v8::MicrotasksScope microtasks(isolate, context->GetMicrotaskQueue(),
                                 v8::MicrotasksScope::kDoNotRunMicrotasks);
  v8::Local<v8::Value> result;
  if (error == mojom::SolanaProviderError::kSuccess) {
    result = CreateTransaction(context, serialized_tx, version);
  } else {
    base::Value formed_response =
        GetSolanaProviderErrorDictionary(error, error_message);
    result = v8_value_converter_->ToV8Value(formed_response, context);
  }

  SendResponse(std::move(global_context), std::move(promise_resolver), isolate,
               result, error == mojom::SolanaProviderError::kSuccess);
}

void JSSolanaProvider::OnSignAllTransactions(
    v8::Global<v8::Context> global_context,
    v8::Global<v8::Promise::Resolver> promise_resolver,
    v8::Isolate* isolate,
    mojom::SolanaProviderError error,
    const std::string& error_message,
    const std::vector<std::vector<uint8_t>>& serialized_txs,
    const std::vector<mojom::SolanaMessageVersion>& versions) {
  CHECK(serialized_txs.size() == versions.size());
  v8::HandleScope handle_scope(isolate);
  v8::Local<v8::Context> context = global_context.Get(isolate);
  v8::Context::Scope context_scope(context);
  v8::MicrotasksScope microtasks(isolate, context->GetMicrotaskQueue(),
                                 v8::MicrotasksScope::kDoNotRunMicrotasks);
  v8::Local<v8::Value> result;
  if (error == mojom::SolanaProviderError::kSuccess) {
    size_t serialized_txs_length = serialized_txs.size();
    v8::Local<v8::Array> tx_array =
        v8::Array::New(v8::Isolate::GetCurrent(), serialized_txs_length);
    for (size_t i = 0; i < serialized_txs_length; ++i) {
      v8::Local<v8::Value> transaction =
          CreateTransaction(context, serialized_txs[i], versions[i]);

      CHECK(tx_array->CreateDataProperty(context, i, transaction).ToChecked());
    }
    result = tx_array;
  } else {
    base::Value formed_response =
        GetSolanaProviderErrorDictionary(error, error_message);
    result = v8_value_converter_->ToV8Value(formed_response,
                                            global_context.Get(isolate));
  }

  SendResponse(std::move(global_context), std::move(promise_resolver), isolate,
               result, error == mojom::SolanaProviderError::kSuccess);
}

void JSSolanaProvider::OnRequest(
    v8::Global<v8::Context> global_context,
    v8::Global<v8::Promise::Resolver> promise_resolver,
    v8::Isolate* isolate,
    const std::string& method,
    mojom::SolanaProviderError error,
    const std::string& error_message,
    base::DictValue result) {
  v8::HandleScope handle_scope(isolate);
  v8::Local<v8::Context> context = global_context.Get(isolate);
  v8::MicrotasksScope microtasks(isolate, context->GetMicrotaskQueue(),
                                 v8::MicrotasksScope::kDoNotRunMicrotasks);
  v8::Context::Scope context_scope(context);
  v8::Local<v8::Value> v8_result;
  if (error == mojom::SolanaProviderError::kSuccess) {
    if (method == "connect") {
      const std::string* public_key = result.FindString(kPublicKey);
      DCHECK(public_key);

      connected_account_address_ = *public_key;
      v8::Local<v8::Value> v8_public_key =
          CreatePublicKey(context, *public_key);
      v8::Local<v8::Object> object = v8::Object::New(isolate);
      CHECK(CreateDataProperty(context, object, kPublicKey, v8_public_key)
                .ToChecked());
      v8_result = object;
    } else {
      // Dictionary to object
      base::Value value(std::move(result));
      v8_result =
          v8_value_converter_->ToV8Value(value, global_context.Get(isolate));
    }
  } else {
    base::Value formed_response =
        GetSolanaProviderErrorDictionary(error, error_message);
    v8_result = v8_value_converter_->ToV8Value(formed_response,
                                               global_context.Get(isolate));
  }

  SendResponse(std::move(global_context), std::move(promise_resolver), isolate,
               v8_result, error == mojom::SolanaProviderError::kSuccess);
}

void JSSolanaProvider::SendResponse(
    v8::Global<v8::Context> global_context,
    v8::Global<v8::Promise::Resolver> promise_resolver,
    v8::Isolate* isolate,
    v8::Local<v8::Value> response,
    bool success) {
  v8::HandleScope handle_scope(isolate);
  v8::Local<v8::Context> context = global_context.Get(isolate);
  v8::MicrotasksScope microtasks(isolate, context->GetMicrotaskQueue(),
                                 v8::MicrotasksScope::kDoNotRunMicrotasks);
  v8::Context::Scope context_scope(context);

  v8::Local<v8::Promise::Resolver> resolver = promise_resolver.Get(isolate);
  if (success) {
    std::ignore = resolver->Resolve(context, response);
  } else {
    std::ignore = resolver->Reject(context, response);
  }
}

base::expected<std::string, JSSolanaProvider::TransactionParamError>
JSSolanaProvider::GetSerializedMessage(v8::Local<v8::Value> transaction) {
  if (!render_frame()) {
    return base::unexpected(TransactionParamError::kInvalidTransaction);
  }
  v8::Isolate* isolate =
      render_frame()->GetWebFrame()->GetAgentGroupScheduler()->Isolate();
  v8::Local<v8::Context> context = isolate->GetCurrentContext();

  v8::MaybeLocal<v8::Value> serialized_msg;
  v8::Local<v8::Value> versioned_message;
  CHECK(
      GetProperty(context, transaction, kMessage).ToLocal(&versioned_message));
  if (versioned_message->IsObject()) {  // VersionedTransaction
    serialized_msg =
        CallMethodOfObject(render_frame()->GetWebFrame(), versioned_message,
                           kSerialize, std::vector<v8::Local<v8::Value>>());
  } else {  // Transaction
    serialized_msg = CallMethodOfObject(render_frame()->GetWebFrame(),
                                        transaction, kSerializeMessage,
                                        std::vector<v8::Local<v8::Value>>());
  }

  if (serialized_msg.IsEmpty()) {
    return base::unexpected(TransactionParamError::kInvalidTransaction);
  }

  std::unique_ptr<base::Value> blob_value = v8_value_converter_->FromV8Value(
      serialized_msg.ToLocalChecked(), context);
  if (!blob_value) {
    return base::unexpected(TransactionParamError::kConversionFailed);
  }
  if (!blob_value->is_blob()) {
    return base::unexpected(TransactionParamError::kInvalidTransaction);
  }

  return Base58Encode(blob_value->GetBlob());
}

std::optional<std::vector<uint8_t>>
JSSolanaProvider::GetSignatureBlobFromV8Signature(
    const v8::Local<v8::Value>& v8_signature,
    const v8::Local<v8::Context>& context) {
  std::unique_ptr<base::Value> sig_blob_value =
      v8_value_converter_->FromV8Value(v8_signature, context);
  if (!sig_blob_value || !sig_blob_value->is_blob()) {
    return std::nullopt;
  }

  return std::move(*sig_blob_value).TakeBlob();
}

std::optional<std::string> JSSolanaProvider::GetPubkeyStringFromV8Pubkey(
    const v8::Local<v8::Value>& v8_pubkey_object,
    const v8::Local<v8::Context>& context) {
  v8::MaybeLocal<v8::Value> v8_pubkey =
      CallMethodOfObject(render_frame()->GetWebFrame(), v8_pubkey_object,
                         kToString, std::vector<v8::Local<v8::Value>>());
  if (v8_pubkey.IsEmpty()) {
    return std::nullopt;
  }

  std::unique_ptr<base::Value> pubkey_value =
      v8_value_converter_->FromV8Value(v8_pubkey.ToLocalChecked(), context);
  if (!pubkey_value || !pubkey_value->is_string()) {
    return std::nullopt;
  }

  return pubkey_value->GetString();
}

std::optional<std::vector<mojom::SignaturePubkeyPairPtr>>
JSSolanaProvider::GetSignatures(v8::Local<v8::Value> transaction) {
  if (!render_frame()) {
    return std::nullopt;
  }
  v8::Isolate* isolate =
      render_frame()->GetWebFrame()->GetAgentGroupScheduler()->Isolate();
  v8::Local<v8::Context> context = isolate->GetCurrentContext();

  v8::Local<v8::Value> signatures;
  CHECK(GetProperty(context, transaction, kSignatures).ToLocal(&signatures));
  v8::Local<v8::Array> signatures_array = signatures.As<v8::Array>();
  uint32_t signatures_count = signatures_array->Length();
  std::vector<mojom::SignaturePubkeyPairPtr> sig_pubkey_pairs;
  sig_pubkey_pairs.reserve(signatures_count);

  v8::Local<v8::Value> versioned_message;
  CHECK(
      GetProperty(context, transaction, kMessage).ToLocal(&versioned_message));

  bool is_versioned_transaction = versioned_message->IsObject();

  if (is_versioned_transaction) {
    // Get staticAccountKeys property.
    v8::Local<v8::Value> static_account_keys;
    CHECK(GetProperty(context, versioned_message, kStaticAccountKeys)
              .ToLocal(&static_account_keys));
    v8::Local<v8::Array> static_account_keys_array =
        static_account_keys.As<v8::Array>();
    uint32_t static_account_keys_count = static_account_keys_array->Length();
    if (static_account_keys_count < signatures_count) {
      return std::nullopt;
    }

    for (uint32_t i = 0; i < signatures_count; ++i) {
      // Get signature.
      v8::Local<v8::Value> v8_signature =
          signatures_array->Get(context, i).ToLocalChecked();
      auto signature_blob =
          GetSignatureBlobFromV8Signature(v8_signature, context);
      if (!signature_blob) {
        return std::nullopt;
      }

      // Get pubkey.
      v8::Local<v8::Value> v8_pubkey_object =
          static_account_keys_array->Get(context, i).ToLocalChecked();
      auto pubkey_string =
          GetPubkeyStringFromV8Pubkey(v8_pubkey_object, context);
      if (!pubkey_string) {
        return std::nullopt;
      }
      sig_pubkey_pairs.push_back(mojom::SignaturePubkeyPair::New(
          signature_blob ? mojom::SolanaSignature::New(*signature_blob)
                         : mojom::SolanaSignaturePtr(),
          *pubkey_string));
    }
  } else {  // Transaction
    for (uint32_t i = 0; i < signatures_count; ++i) {
      // Get signature.
      v8::Local<v8::Value> v8_signature;
      v8::Local<v8::Value> v8_sig_pubkey_pair =
          signatures_array->Get(context, i).ToLocalChecked();
      CHECK(GetProperty(context, v8_sig_pubkey_pair, kSignature)
                .ToLocal(&v8_signature));
      std::optional<std::vector<uint8_t>> signature_blob = std::nullopt;
      if (!v8_signature->IsNullOrUndefined()) {
        signature_blob = GetSignatureBlobFromV8Signature(v8_signature, context);
        if (!signature_blob) {
          return std::nullopt;
        }
      }

      // Get pubkey.
      v8::Local<v8::Value> v8_pubkey_object;
      CHECK(GetProperty(context, v8_sig_pubkey_pair, kPublicKey)
                .ToLocal(&v8_pubkey_object));
      auto pubkey_string =
          GetPubkeyStringFromV8Pubkey(v8_pubkey_object, context);
      if (!pubkey_string) {
        return std::nullopt;
      }

      sig_pubkey_pairs.push_back(mojom::SignaturePubkeyPair::New(
          signature_blob ? mojom::SolanaSignature::New(*signature_blob)
                         : mojom::SolanaSignaturePtr(),
          *pubkey_string));
    }
  }

  return sig_pubkey_pairs;
}

base::expected<mojom::SolanaSignTransactionParamPtr,
               JSSolanaProvider::TransactionParamError>
JSSolanaProvider::GetSignTransactionParam(v8::Local<v8::Value> transaction) {
  ASSIGN_OR_RETURN(auto serialized_message, GetSerializedMessage(transaction));
  auto signatures = GetSignatures(transaction);
  if (!signatures) {
    return base::unexpected(TransactionParamError::kInvalidTransaction);
  }
  return mojom::SolanaSignTransactionParam::New(std::move(serialized_message),
                                                std::move(*signatures));
}

bool JSSolanaProvider::LoadSolanaWeb3ModuleIfNeeded(v8::Isolate* isolate) {
  if (!render_frame()) {
    return false;
  }
  if (!solana_web3_module_.IsEmpty()) {
    return true;
  }

  std::string solana_web3_module_str = base::StrCat(
      {"(function() {", LoadDataResource(IDR_BRAVE_WALLET_SOLANA_WEB3_JS),
       "return solanaWeb3; })()"});

  v8::Local<v8::Value> solana_web3_module;
  // loading SolanaWeb3 module failed
  if (!ExecuteScript(render_frame()->GetWebFrame(), solana_web3_module_str)
           .ToLocal(&solana_web3_module)) {
    return false;
  }
  solana_web3_module_.Reset(isolate, solana_web3_module);
  return true;
}

v8::Local<v8::Value> JSSolanaProvider::CreatePublicKey(
    v8::Local<v8::Context> context,
    const std::string& base58_str) {
  v8::Isolate* isolate = v8::Isolate::GetCurrent();
  v8::MicrotasksScope microtasks(isolate, context->GetMicrotaskQueue(),
                                 v8::MicrotasksScope::kDoNotRunMicrotasks);
  v8::Context::Scope context_scope(context);

  if (!LoadSolanaWeb3ModuleIfNeeded(isolate)) {
    return v8::Undefined(isolate);
  }

  v8::Local<v8::Value> public_key_module;
  CHECK(GetProperty(context, solana_web3_module_.Get(isolate), kPublicKeyModule)
            .ToLocal(&public_key_module));

  const base::Value base58_str_value(base58_str);
  v8::Local<v8::Value> args[] = {
      v8_value_converter_->ToV8Value(base58_str_value, context)};

  v8::MaybeLocal<v8::Value> public_key =
      public_key_module.As<v8::Object>()->CallAsConstructor(
          context, sizeof(args) / sizeof(args[0]), args);

  if (public_key.IsEmpty()) {
    return v8::Undefined(isolate);
  }

  return public_key.ToLocalChecked();
}

v8::Local<v8::Value> JSSolanaProvider::CreateTransaction(
    v8::Local<v8::Context> context,
    const std::vector<uint8_t> serialized_tx,
    mojom::SolanaMessageVersion version) {
  v8::Isolate* isolate = v8::Isolate::GetCurrent();
  if (!render_frame()) {
    return v8::Undefined(isolate);
  }

  v8::MicrotasksScope microtasks(isolate, context->GetMicrotaskQueue(),
                                 v8::MicrotasksScope::kDoNotRunMicrotasks);
  v8::Context::Scope context_scope(context);

  if (!LoadSolanaWeb3ModuleIfNeeded(isolate)) {
    return v8::Undefined(isolate);
  }

  const base::Value serialized_tx_value(serialized_tx);
  v8::Local<v8::ArrayBuffer> serialized_tx_array_buffer =
      v8_value_converter_->ToV8Value(serialized_tx_value, context)
          .As<v8::ArrayBuffer>();
  std::vector<v8::Local<v8::Value>> args;
  args.push_back(v8::Uint8Array::New(serialized_tx_array_buffer, 0,
                                     serialized_tx_array_buffer->ByteLength()));

  v8::MaybeLocal<v8::Value> transaction;  // Transaction | VersionedTransaction
  if (version == mojom::SolanaMessageVersion::kLegacy) {
    v8::Local<v8::Value> transaction_module;
    CHECK(GetProperty(context, solana_web3_module_.Get(isolate),
                      kTransactionModule)
              .ToLocal(&transaction_module));
    transaction =
        CallMethodOfObject(render_frame()->GetWebFrame(), transaction_module,
                           kTransactionFrom, std::move(args));
  } else if (version == mojom::SolanaMessageVersion::kV0) {
    v8::Local<v8::Value> versioned_transaction_module;
    CHECK(GetProperty(context, solana_web3_module_.Get(isolate),
                      kVersionedTransactionModule)
              .ToLocal(&versioned_transaction_module));
    transaction = CallMethodOfObject(render_frame()->GetWebFrame(),
                                     versioned_transaction_module, kDeserialize,
                                     std::move(args));
  } else {
    NOTREACHED();
  }

  if (transaction.IsEmpty()) {
    return v8::Undefined(isolate);
  }

  return transaction.ToLocalChecked();
}

}  // namespace brave_wallet
