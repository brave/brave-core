/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_WALLET_RENDERER_JS_SOLANA_PROVIDER_H_
#define BRAVE_COMPONENTS_BRAVE_WALLET_RENDERER_JS_SOLANA_PROVIDER_H_

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/memory/weak_ptr.h"
#include "base/types/expected.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "content/public/renderer/render_frame.h"
#include "content/public/renderer/render_frame_observer.h"
#include "content/public/renderer/v8_value_converter.h"
#include "gin/arguments.h"
#include "gin/wrappable.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "v8/include/cppgc/prefinalizer.h"

namespace brave_wallet {

class JSSolanaProvider final : public gin::Wrappable<JSSolanaProvider>,
                               public content::RenderFrameObserver,
                               public mojom::SolanaEventsListener {
  // Stops observing the frame before the GC frees this object.
  CPPGC_USING_PRE_FINALIZER(JSSolanaProvider, Cleanup);

 public:
  explicit JSSolanaProvider(content::RenderFrame* render_frame);
  ~JSSolanaProvider() override;
  JSSolanaProvider(const JSSolanaProvider&) = delete;
  JSSolanaProvider& operator=(const JSSolanaProvider&) = delete;

  static constexpr gin::WrapperInfo kWrapperInfo = {{gin::kEmbedderNativeGin},
                                                    gin::kSolanaProvider};

  static void Install(bool allow_overwrite_window_solana,
                      base::WeakPtr<content::RenderFrame> weak_render_frame);

  // gin::WrappableBase
  gin::ObjectTemplateBuilder GetObjectTemplateBuilder(
      v8::Isolate* isolate) override;
  const gin::WrapperInfo* wrapper_info() const override;

  // mojom::SolanaEventsListener
  void AccountChangedEvent(const std::optional<std::string>& account) override;
  void DisconnectEvent() override;

 private:
  void Cleanup();

  // RenderFrameObserver implementation.
  void OnDestruct() override;
  void WillReleaseScriptContext(v8::Local<v8::Context>,
                                int32_t world_id) override;

  bool EnsureConnected();

  bool GetIsPhantom(gin::Arguments* arguments);
  bool GetIsBraveWallet(gin::Arguments* arguments);
  bool GetIsConnected(gin::Arguments* arguments);
  // returns solanaWeb3.PublicKey
  v8::Local<v8::Value> GetPublicKey(gin::Arguments* arguments);
  // ({onlyIfTrusted}) => Promise<{ publicKey: solanaWeb3.PublicKey }>
  // {onlyIfTrusted} is optional
  v8::Local<v8::Promise> Connect(gin::Arguments* arguments);
  // () => Promise<undefined>
  v8::Local<v8::Promise> Disconnect(gin::Arguments* arguments);
  // (solanaWeb3.Transaction) => Promise<
  //  { publicKey: <base58 encoded string>,
  //    signature: <base58 encoded string>}>
  v8::Local<v8::Promise> SignAndSendTransaction(gin::Arguments* arguments);
  // (Uint8Array, string display) => Promise<
  //  { publicKey: <solanaWeb3.PublicKey>,
  //    signature: <Uint8Array>}>
  // display encoding is optional
  v8::Local<v8::Promise> SignMessage(gin::Arguments* arguments);
  // It takes { method: <string>, pararms: {...} and return promise accroding to
  // the method:
  // - connect => { publicKey: solanaWeb3.PublicKey}
  // - disconnect => {}
  // - signTransaction => { publicKey: <base58 encoded string>,
  //                        signature: <base58 encoded string>}
  // - signAndSendTransaction => { publicKey: <base58 encoded string>,
  //                               signature: <base58 encoded string>}
  // - signAllTransactions => { publicKey: <base58 encoded string>,
  //                            signature: <base58 encoded string>[]}
  // - signMessage => { publicKey: <base58 encoded string>,
  //                    signature: <base58 encoded string>}
  v8::Local<v8::Promise> Request(gin::Arguments* arguments);
  // Deprecated
  // (solanaWeb3.Transaction) => Promise<solanaWeb3.Transaction>
  v8::Local<v8::Promise> SignTransaction(gin::Arguments* arguments);
  // Deprecated
  // (solanaWeb3.Transaction[]) => Promise<solanaWeb3.Transaction[]>
  v8::Local<v8::Promise> SignAllTransactions(gin::Arguments* arguments);

  void WalletStandardInit(gin::Arguments* arguments);

  void FireEvent(const std::string& event,
                 std::vector<v8::Local<v8::Value>>&& event_args);

  void OnConnect(v8::Global<v8::Context> global_context,
                 v8::Global<v8::Promise::Resolver> promise_resolver,
                 v8::Isolate* isolate,
                 mojom::SolanaProviderError error,
                 const std::string& error_message,
                 const std::string& public_key);

  void OnSignAndSendTransaction(
      v8::Global<v8::Context> global_context,
      v8::Global<v8::Promise::Resolver> promise_resolver,
      v8::Isolate* isolate,
      mojom::SolanaProviderError error,
      const std::string& error_message,
      base::DictValue result);

  void OnSignMessage(v8::Global<v8::Context> global_context,
                     v8::Global<v8::Promise::Resolver> promise_resolver,
                     v8::Isolate* isolate,
                     mojom::SolanaProviderError error,
                     const std::string& error_message,
                     base::DictValue result);

  void OnSignTransaction(v8::Global<v8::Context> global_context,
                         v8::Global<v8::Promise::Resolver> promise_resolver,
                         v8::Isolate* isolate,
                         mojom::SolanaProviderError error,
                         const std::string& error_message,
                         const std::vector<uint8_t>& serialized_tx,
                         mojom::SolanaMessageVersion version);

  void OnSignAllTransactions(
      v8::Global<v8::Context> global_context,
      v8::Global<v8::Promise::Resolver> promise_resolver,
      v8::Isolate* isolate,
      mojom::SolanaProviderError error,
      const std::string& error_message,
      const std::vector<std::vector<uint8_t>>& serialized_txs,
      const std::vector<mojom::SolanaMessageVersion>& versions);

  void OnRequest(v8::Global<v8::Context> global_context,
                 v8::Global<v8::Promise::Resolver> promise_resolver,
                 v8::Isolate* isolate,
                 const std::string& method,
                 mojom::SolanaProviderError error,
                 const std::string& error_message,
                 base::DictValue result);

  void SendResponse(v8::Global<v8::Context> global_context,
                    v8::Global<v8::Promise::Resolver> promise_resolver,
                    v8::Isolate* isolate,
                    v8::Local<v8::Value> response,
                    bool success);

  v8::Local<v8::Promise> RejectInvalidParams(
      v8::Local<v8::Context> context,
      v8::Local<v8::Promise::Resolver> resolver);

  enum class TransactionParamError { kInvalidTransaction, kConversionFailed };
  v8::Local<v8::Promise> HandleTransactionParamError(
      TransactionParamError error,
      gin::Arguments* arguments,
      v8::Local<v8::Promise::Resolver> resolver);

  base::expected<std::string, TransactionParamError> GetSerializedMessage(
      v8::Local<v8::Value> transaction);

  std::optional<std::vector<uint8_t>> GetSignatureBlobFromV8Signature(
      const v8::Local<v8::Value>& v8_signature,
      const v8::Local<v8::Context>& context);

  std::optional<std::string> GetPubkeyStringFromV8Pubkey(
      const v8::Local<v8::Value>& v8_pubkey_object,
      const v8::Local<v8::Context>& context);

  std::optional<std::vector<mojom::SignaturePubkeyPairPtr>> GetSignatures(
      v8::Local<v8::Value> transaction);

  base::expected<mojom::SolanaSignTransactionParamPtr, TransactionParamError>
  GetSignTransactionParam(v8::Local<v8::Value> transaction);

  bool LoadSolanaWeb3ModuleIfNeeded(v8::Isolate* isolate);

  // Use @solana/web3.js and create publicKey from base58 string.
  v8::Local<v8::Value> CreatePublicKey(v8::Local<v8::Context> context,
                                       const std::string& base58_str);

  // Use @solana/web3.js and create Transaction or VersionedTransaction from
  // serialized tx.
  v8::Local<v8::Value> CreateTransaction(
      v8::Local<v8::Context> context,
      const std::vector<uint8_t> serialized_tx,
      mojom::SolanaMessageVersion version);

  std::optional<std::string> connected_account_address_;
  bool wallet_standard_loaded_ = false;
  v8::Global<v8::Value> solana_web3_module_;
  std::unique_ptr<content::V8ValueConverter> v8_value_converter_;
  mojo::Remote<mojom::SolanaProvider> solana_provider_;
  mojo::Receiver<mojom::SolanaEventsListener> receiver_{this};
  base::WeakPtrFactory<JSSolanaProvider> weak_ptr_factory_{this};
};

}  // namespace brave_wallet

#endif  // BRAVE_COMPONENTS_BRAVE_WALLET_RENDERER_JS_SOLANA_PROVIDER_H_
