// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include <optional>
#include <string>
#include <vector>

#include "base/containers/span.h"
#include "base/memory/unsafe_shared_memory_region.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/test_future.h"
#include "brave/browser/brave_wallet/brave_wallet_service_factory.h"
#include "brave/browser/brave_wallet/zcash_core/zcash_core_host_controller.h"
#include "brave/components/brave_wallet/browser/brave_wallet_service.h"
#include "brave/components/brave_wallet/browser/internal/hd_key.h"
#include "brave/components/brave_wallet/browser/zcash/rust/orchard_test_utils.h"
#include "brave/components/brave_wallet/browser/zcash/rust/zcash_proposal.h"
#include "brave/components/brave_wallet/browser/zcash/rust/zcash_proven_transaction.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_core_client.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_core_converters.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_tx_test_data.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_wallet_service.h"
#include "brave/components/brave_wallet/common/features.h"
#include "brave/components/brave_wallet/common/hash_utils.h"
#include "brave/components/brave_wallet/common/hex_utils.h"
#include "brave/components/brave_wallet/common/zcash_core.mojom.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/test/base/chrome_test_utils.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/render_process_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/result_codes.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace brave_wallet {

namespace {

using FeeFuture = base::test::TestFuture<std::optional<uint64_t>,
                                         const std::optional<std::string>&>;
using ProposalFuture =
    base::test::TestFuture<mojom::ZCashCoreProposalPtr,
                           const std::optional<std::string>&>;
using ProvenFuture =
    base::test::TestFuture<mojom::ZCashCoreProvenTransactionPtr,
                           const std::optional<std::string>&>;
using ExtractedFuture =
    base::test::TestFuture<mojom::ZCashCoreExtractedTransactionPtr,
                           const std::optional<std::string>&>;

namespace td = zcash_test_data;

constexpr uint32_t kNu6_3BranchId = 0x37a5165b;
constexpr uint32_t kNu6_3TargetHeight = 3450000u;

template <size_t N>
std::array<uint8_t, N> FromHex(const char* hex_without_prefix) {
  std::array<uint8_t, N> result{};
  EXPECT_TRUE(PrefixedHexStringToFixed(base::StrCat({"0x", hex_without_prefix}),
                                       result));
  return result;
}

std::vector<uint8_t> P2pkhScript(base::span<const uint8_t> pubkey) {
  std::vector<uint8_t> script = {0x76, 0xa9, 0x14};
  auto hash = Hash160(pubkey);
  script.insert(script.end(), hash.begin(), hash.end());
  script.push_back(0x88);
  script.push_back(0xac);
  return script;
}

OrchardInput CapturedInput(uint32_t amount,
                           const char* addr,
                           const char* rho,
                           const char* seed,
                           uint32_t position,
                           base::span<const char* const> merkle_path) {
  OrchardInput input;
  input.note.amount = amount;
  input.note.addr = FromHex<kOrchardRawBytesSize>(addr);
  input.note.rho = FromHex<kOrchardNoteRhoSize>(rho);
  input.note.seed = FromHex<kOrchardNoteRSeedSize>(seed);
  input.witness = OrchardNoteWitness();
  input.witness->position = position;
  for (const char* hash : merkle_path) {
    input.witness->merkle_path.push_back(
        FromHex<kOrchardShardTreeHashSize>(hash));
  }
  return input;
}

std::vector<OrchardInput> FixtureInputs() {
  return {CapturedInput(td::kV6OrchardToTransparentSpend0Amount,
                        td::kV6OrchardToTransparentSpend0Addr,
                        td::kV6OrchardToTransparentSpend0Rho,
                        td::kV6OrchardToTransparentSpend0Seed,
                        td::kV6OrchardToTransparentSpend0WitnessPosition,
                        td::kV6OrchardToTransparentSpend0MerklePath),
          CapturedInput(td::kV6OrchardToTransparentSpend1Amount,
                        td::kV6OrchardToTransparentSpend1Addr,
                        td::kV6OrchardToTransparentSpend1Rho,
                        td::kV6OrchardToTransparentSpend1Seed,
                        td::kV6OrchardToTransparentSpend1WitnessPosition,
                        td::kV6OrchardToTransparentSpend1MerklePath)};
}

orchard::ZCashTxBuildRequest MakeV6Request() {
  orchard::ZCashTxBuildRequest request;
  request.target_height = kNu6_3TargetHeight;
  request.expiry_height = kNu6_3TargetHeight + 20;
  request.lock_time = kNu6_3TargetHeight - 1;
  request.consensus_branch_id = kNu6_3BranchId;
  request.is_v6 = true;
  request.fvk =
      FromHex<kOrchardFullViewKeySize>(td::kV6OrchardToTransparentFvk);
  return request;
}

orchard::ZCashProposeRequest MakeProposeRequest(
    orchard::ZCashProposalPool source) {
  orchard::ZCashProposeRequest request;
  request.target_height = kNu6_3TargetHeight;
  request.anchor_height = kNu6_3TargetHeight - 10;
  request.source_pool = source;
  request.fvk =
      FromHex<kOrchardFullViewKeySize>(td::kV6OrchardToTransparentFvk);
  if (source == orchard::ZCashProposalPool::kTransparent) {
    for (uint8_t id : {1, 2, 3}) {
      orchard::ZCashProposeRequest::Utxo utxo;
      utxo.txid.fill(id);
      utxo.value = 20000u * id;
      utxo.script_pubkey = P2pkhScript(std::vector<uint8_t>(33, id));
      utxo.mined_height = kNu6_3TargetHeight - 100;
      request.utxos.push_back(std::move(utxo));
    }
    return request;
  }
  uint32_t id = 10;
  for (const auto& input : FixtureInputs()) {
    orchard::ZCashProposeRequest::Note note;
    note.id = id++;
    note.pool = source;
    note.note = input.note;
    note.note.block_id = kNu6_3TargetHeight - 100;
    note.note.orchard_commitment_tree_position = input.witness->position;
    note.note.note_version =
        source == orchard::ZCashProposalPool::kIronwood ? 3 : 2;
    request.notes.push_back(std::move(note));
  }
  return request;
}

mojom::ZCashCoreFeeShapePtr TransparentShape() {
  auto shape = mojom::ZCashCoreFeeShape::New();
  shape->transparent_inputs = 1;
  shape->transparent_outputs = 1;
  return shape;
}

}  // namespace

class ZCashCoreBrowserTest : public InProcessBrowserTest {
 public:
  ZCashCoreBrowserTest() {
    feature_list_.InitAndEnableFeature(
        features::kBraveWalletZCashWasmCoreFeature);
  }

 protected:
  ZCashCoreClient* client() {
    auto* wallet = BraveWalletServiceFactory::GetServiceForContext(
        browser()->GetProfile());
    return wallet->GetZcashWalletService()->zcash_core_client();
  }

  content::WebContents* host_web_contents() {
    return static_cast<ZCashCoreHostController*>(
               client()->launcher_for_testing())
        ->GetWebContentsForTesting();
  }

 private:
  base::test::ScopedFeatureList feature_list_;
};

// Fee through the hidden page, Worker and wasm core.
IN_PROC_BROWSER_TEST_F(ZCashCoreBrowserTest, CalculateFee) {
  ASSERT_TRUE(client());
  FeeFuture fee;
  client()->CalculateFee(TransparentShape(), fee.GetCallback());
  EXPECT_EQ(fee.Get<1>(), std::nullopt);
  // ZIP 317: two logical actions.
  EXPECT_EQ(fee.Get<0>(), 10000u);
  EXPECT_TRUE(client()->IsBoundForTesting());
}

// The seed crosses into the page in shared memory, is wiped there and the
// derived keys match zcash-test-vectors.
IN_PROC_BROWSER_TEST_F(ZCashCoreBrowserTest, DeriveOrchardAccounts) {
  ASSERT_TRUE(client());
  auto region = base::UnsafeSharedMemoryRegion::Create(32);
  ASSERT_TRUE(region.IsValid());
  auto mapping = region.Map();
  auto seed = mapping.GetMemoryAsSpan<uint8_t>();
  for (size_t i = 0; i < seed.size(); ++i) {
    seed[i] = static_cast<uint8_t>(i);
  }

  base::test::TestFuture<
      std::optional<std::vector<mojom::ZCashCoreOrchardAccountKeysPtr>>,
      const std::optional<std::string>&>
      keys;
  client()->DeriveOrchardAccounts(std::move(region), 32, /*testnet=*/false,
                                  {0, 1}, keys.GetCallback());
  ASSERT_EQ(keys.Get<1>(), std::nullopt);
  const auto& accounts = keys.Get<0>();
  ASSERT_TRUE(accounts);
  ASSERT_EQ(accounts->size(), 2u);
  EXPECT_EQ(base::HexEncodeLower(base::span(accounts->at(0)->fvk).first(12u)),
            "7648764a4567b7165410bc31");
  EXPECT_EQ(accounts->at(0)->spending_key.size(), 32u);

  for (uint8_t byte : seed) {
    EXPECT_EQ(byte, 0) << "seed not wiped by the page";
  }
}

// A killed renderer fails nothing pending forever: the next call relaunches.
IN_PROC_BROWSER_TEST_F(ZCashCoreBrowserTest, RelaunchesAfterRendererKill) {
  ASSERT_TRUE(client());
  FeeFuture fee;
  client()->CalculateFee(TransparentShape(), fee.GetCallback());
  ASSERT_EQ(fee.Get<0>(), 10000u);

  auto* process = host_web_contents()->GetPrimaryMainFrame()->GetProcess();
  content::RenderProcessHostWatcher exit_watcher(
      process, content::RenderProcessHostWatcher::WATCH_FOR_PROCESS_EXIT);
  process->Shutdown(content::RESULT_CODE_KILLED);
  exit_watcher.Wait();

  FeeFuture fee2;
  client()->CalculateFee(TransparentShape(), fee2.GetCallback());
  EXPECT_EQ(fee2.Get<1>(), std::nullopt);
  EXPECT_EQ(fee2.Get<0>(), 10000u);
}

// The page binds nothing outside the launcher's hidden WebContents.
IN_PROC_BROWSER_TEST_F(ZCashCoreBrowserTest, NotBoundInRegularTab) {
  auto* web_contents = chrome_test_utils::GetActiveWebContents(this);
  ASSERT_TRUE(content::NavigateToURL(web_contents,
                                     GURL("chrome-untrusted://zcash-core/")));
  EXPECT_FALSE(client()->IsBoundForTesting());
}

// Input selection through the wasm core matches the in-process core.
IN_PROC_BROWSER_TEST_F(ZCashCoreBrowserTest, ProposeMatchesNative) {
  ASSERT_TRUE(client());
  std::vector<orchard::ZCashProposeRequest> requests;
  {
    auto request = MakeProposeRequest(orchard::ZCashProposalPool::kTransparent);
    request.recipient = P2pkhScript(std::vector<uint8_t>(33, 9));
    request.amount = 30000u;
    requests.push_back(std::move(request));
  }
  {
    auto request = MakeProposeRequest(orchard::ZCashProposalPool::kOrchard);
    request.recipient = P2pkhScript(std::vector<uint8_t>(33, 9));
    request.amount = 100000u;
    requests.push_back(std::move(request));
  }
  {
    auto request = MakeProposeRequest(orchard::ZCashProposalPool::kIronwood);
    request.recipient =
        FromHex<kOrchardRawBytesSize>(td::kV6OrchardToTransparentOutput0Addr);
    request.amount = 60000u;
    requests.push_back(std::move(request));
  }

  for (size_t i = 0; i < requests.size(); ++i) {
    SCOPED_TRACE(i);
    auto native = orchard::ProposeZCashTransaction(requests[i]);
    ASSERT_TRUE(native.has_value()) << native.error();

    ProposalFuture future;
    client()->Propose(ToMojomProposeRequest(requests[i]), future.GetCallback());
    ASSERT_EQ(future.Get<1>(), std::nullopt);
    auto wasm = FromMojomProposal(*future.Get<0>());
    ASSERT_TRUE(wasm);

    EXPECT_EQ(wasm->fee, native->fee);
    EXPECT_EQ(wasm->note_ids, native->note_ids);
    EXPECT_EQ(wasm->utxo_indices, native->utxo_indices);
    EXPECT_EQ(wasm->payment_pool, native->payment_pool);
    EXPECT_EQ(wasm->payment_value, native->payment_value);
    ASSERT_EQ(wasm->change.size(), native->change.size());
    for (size_t c = 0; c < wasm->change.size(); ++c) {
      EXPECT_EQ(wasm->change[c].pool, native->change[c].pool);
      EXPECT_EQ(wasm->change[c].value, native->change[c].value);
    }
    EXPECT_EQ(wasm->ironwood_min_actions, native->ironwood_min_actions);
  }
}

// Transparent-only v5 transaction (no proofs): build, sighash, external
// signature and extraction through the wasm core.
IN_PROC_BROWSER_TEST_F(ZCashCoreBrowserTest, TransparentTransaction) {
  ASSERT_TRUE(client());
  auto request = MakeV6Request();
  request.is_v6 = false;
  request.fee = 10000u;

  std::array<uint8_t, 32> private_key;
  private_key.fill(5);
  auto key = HDKey::GenerateFromPrivateKey(private_key);
  ASSERT_TRUE(key);
  orchard::ZCashTxBuildRequest::TransparentInput input;
  input.txid.fill(0xcd);
  input.index = 0;
  input.value = 50000u;
  input.pubkey = key->GetPublicKeyBytes();
  input.script_pubkey = P2pkhScript(input.pubkey);
  request.transparent_inputs.push_back(input);
  orchard::ZCashTxBuildRequest::TransparentOutput output;
  output.script_pubkey = P2pkhScript(std::vector<uint8_t>(33, 3));
  output.value = input.value - request.fee;
  request.transparent_outputs.push_back(output);

  ProvenFuture proven;
  client()->CreateProvenTransaction(ToMojomTxRequest(request),
                                    proven.GetCallback());
  ASSERT_EQ(proven.Get<1>(), std::nullopt);
  ASSERT_EQ(proven.Get<0>()->transparent_sighashes.size(), 1u);
  std::array<uint8_t, 32> sighash;
  base::span(sighash).copy_from(proven.Get<0>()->transparent_sighashes[0]);
  auto signature = key->SignDer(sighash);
  ASSERT_TRUE(signature);

  ExtractedFuture extracted;
  client()->Finalize(proven.Get<0>()->proven_tx, {*signature},
                     base::UnsafeSharedMemoryRegion(), extracted.GetCallback());
  ASSERT_EQ(extracted.Get<1>(), std::nullopt);
  auto tx = FromMojomExtractedTransaction(*extracted.Get<0>());
  ASSERT_TRUE(tx);

  orchard::TransparentPrevoutForTesting prevout;
  prevout.txid = input.txid;
  prevout.index = input.index;
  prevout.amount = input.value;
  prevout.script_pubkey = input.script_pubkey;
  EXPECT_EQ("",
            orchard::VerifyZCashTransactionForTesting(tx->raw_tx, {prevout}));

  // A tampered proven transaction is rejected rather than trusted.
  auto tampered = proven.Get<0>()->proven_tx;
  tampered[0] ^= 1;
  ExtractedFuture rejected;
  client()->Finalize(tampered, {*signature}, base::UnsafeSharedMemoryRegion(),
                     rejected.GetCallback());
  EXPECT_FALSE(rejected.Get<0>());
  EXPECT_TRUE(rejected.Get<1>());
}

// Spends real mainnet Orchard notes to a transparent output in the wasm core;
// the spending key travels in shared memory and is wiped by the page.
//
// MANUAL_ (run with --run-manual): proving four actions with the single
// threaded wasm core takes ~30s, too close to the test launcher timeout.
IN_PROC_BROWSER_TEST_F(ZCashCoreBrowserTest,
                       MANUAL_OrchardToTransparentTransaction) {
  ASSERT_TRUE(client());
  auto request = MakeV6Request();
  request.fee = 20000u;
  request.orchard.inputs = FixtureInputs();
  request.orchard.tree_state = *PrefixedHexStringToBytes(
      base::StrCat({"0x", td::kV6OrchardToTransparentTreeState}));
  OrchardOutput change;
  change.value = td::kV6OrchardToTransparentOutput0Value;
  change.addr =
      FromHex<kOrchardRawBytesSize>(td::kV6OrchardToTransparentOutput0Addr);
  request.orchard.outputs.push_back(change);
  orchard::ZCashTxBuildRequest::TransparentOutput output;
  output.script_pubkey = P2pkhScript(std::vector<uint8_t>(33, 2));
  output.value = td::kV6OrchardToTransparentSpend0Amount +
                 td::kV6OrchardToTransparentSpend1Amount -
                 td::kV6OrchardToTransparentOutput0Value - request.fee;
  request.transparent_outputs.push_back(output);

  ProvenFuture proven;
  client()->CreateProvenTransaction(ToMojomTxRequest(request),
                                    proven.GetCallback());
  ASSERT_EQ(proven.Get<1>(), std::nullopt);
  ASSERT_TRUE(proven.Get<0>());
  EXPECT_TRUE(proven.Get<0>()->transparent_sighashes.empty());

  auto region = base::UnsafeSharedMemoryRegion::Create(kOrchardSpendingKeySize);
  auto mapping = region.Map();
  mapping.GetMemoryAsSpan<uint8_t>().copy_from(
      FromHex<kOrchardSpendingKeySize>(td::kV6OrchardToTransparentSk));

  ExtractedFuture extracted;
  client()->Finalize(proven.Get<0>()->proven_tx, {}, std::move(region),
                     extracted.GetCallback());
  ASSERT_EQ(extracted.Get<1>(), std::nullopt);
  auto tx = FromMojomExtractedTransaction(*extracted.Get<0>());
  ASSERT_TRUE(tx);
  EXPECT_EQ("", orchard::VerifyZCashTransactionForTesting(tx->raw_tx, {}));
  for (uint8_t byte : mapping.GetMemoryAsSpan<uint8_t>()) {
    EXPECT_EQ(byte, 0) << "spending key not wiped by the page";
  }

  // Without the key the shielded spends can't be signed.
  ExtractedFuture unsigned_tx;
  client()->Finalize(proven.Get<0>()->proven_tx, {},
                     base::UnsafeSharedMemoryRegion(),
                     unsigned_tx.GetCallback());
  EXPECT_FALSE(unsigned_tx.Get<0>());
  EXPECT_TRUE(unsigned_tx.Get<1>());
}

// Shields a transparent coin into Ironwood; the transparent input is signed
// in the browser from the sighash the core returns. MANUAL_ for the same
// reason as above.
IN_PROC_BROWSER_TEST_F(ZCashCoreBrowserTest,
                       MANUAL_TransparentToIronwoodTransaction) {
  ASSERT_TRUE(client());
  auto request = MakeV6Request();
  // ZIP 317: 1 transparent input + 2 (padded) Ironwood actions.
  request.fee = 15000u;

  std::array<uint8_t, 32> private_key;
  private_key.fill(7);
  auto key = HDKey::GenerateFromPrivateKey(private_key);
  ASSERT_TRUE(key);
  orchard::ZCashTxBuildRequest::TransparentInput input;
  input.txid.fill(0xab);
  input.index = 1;
  input.value = 100000u;
  input.pubkey = key->GetPublicKeyBytes();
  input.script_pubkey = P2pkhScript(input.pubkey);
  request.transparent_inputs.push_back(input);
  OrchardOutput output;
  output.value = input.value - request.fee;
  output.addr =
      FromHex<kOrchardRawBytesSize>(td::kV6OrchardToTransparentOutput0Addr);
  request.ironwood.outputs.push_back(output);
  request.ironwood.tree_state = *PrefixedHexStringToBytes(
      base::StrCat({"0x", td::kV6OrchardToTransparentTreeState}));

  ProvenFuture proven;
  client()->CreateProvenTransaction(ToMojomTxRequest(request),
                                    proven.GetCallback());
  ASSERT_EQ(proven.Get<1>(), std::nullopt);
  ASSERT_EQ(proven.Get<0>()->transparent_sighashes.size(), 1u);
  std::array<uint8_t, 32> sighash;
  base::span(sighash).copy_from(proven.Get<0>()->transparent_sighashes[0]);
  auto signature = key->SignDer(sighash);
  ASSERT_TRUE(signature);

  ExtractedFuture extracted;
  client()->Finalize(proven.Get<0>()->proven_tx, {*signature},
                     base::UnsafeSharedMemoryRegion(), extracted.GetCallback());
  ASSERT_EQ(extracted.Get<1>(), std::nullopt);
  auto tx = FromMojomExtractedTransaction(*extracted.Get<0>());
  ASSERT_TRUE(tx);

  orchard::TransparentPrevoutForTesting prevout;
  prevout.txid = input.txid;
  prevout.index = input.index;
  prevout.amount = input.value;
  prevout.script_pubkey = input.script_pubkey;
  EXPECT_EQ("",
            orchard::VerifyZCashTransactionForTesting(tx->raw_tx, {prevout}));
}

}  // namespace brave_wallet
