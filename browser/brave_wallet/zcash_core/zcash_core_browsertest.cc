// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include <optional>
#include <string>
#include <vector>

#include "base/containers/span.h"
#include "base/containers/to_vector.h"
#include "base/files/scoped_temp_dir.h"
#include "base/memory/unsafe_shared_memory_region.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/test_future.h"
#include "base/threading/thread_restrictions.h"
#include "brave/browser/brave_wallet/brave_wallet_service_factory.h"
#include "brave/browser/brave_wallet/zcash_core/zcash_core_host_controller.h"
#include "brave/components/brave_wallet/browser/bip39.h"
#include "brave/components/brave_wallet/browser/brave_wallet_service.h"
#include "brave/components/brave_wallet/browser/internal/hd_key.h"
#include "brave/components/brave_wallet/browser/internal/hd_key_zip32.h"
#include "brave/components/brave_wallet/browser/internal/orchard_block_scanner.h"
#include "brave/components/brave_wallet/browser/internal/orchard_sync_state.h"
#include "brave/components/brave_wallet/browser/keyring_service.h"
#include "brave/components/brave_wallet/browser/test_utils.h"
#include "brave/components/brave_wallet/browser/zcash/rust/orchard_test_utils.h"
#include "brave/components/brave_wallet/browser/zcash/rust/zcash_proposal.h"
#include "brave/components/brave_wallet/browser/zcash/rust/zcash_proven_transaction.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_core_client.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_core_converters.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_core_tree_runner.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_shield_sync_service.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_tx_test_data.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_wallet_service.h"
#include "brave/components/brave_wallet/common/common_utils.h"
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

// The seed crosses into the page in shared memory, is wiped there (the client
// fails the call otherwise) and does not linger in the core's memory; the
// derived keys match zcash-test-vectors.
IN_PROC_BROWSER_TEST_F(ZCashCoreBrowserTest, DeriveOrchardAccounts) {
  ASSERT_TRUE(client());
  std::array<uint8_t, 32> seed;
  for (size_t i = 0; i < seed.size(); ++i) {
    seed[i] = static_cast<uint8_t>(i);
  }

  base::test::TestFuture<
      std::optional<std::vector<mojom::ZCashCoreOrchardAccountKeysPtr>>,
      const std::optional<std::string>&>
      keys;
  client()->DeriveOrchardAccounts(seed, /*testnet=*/false, {0, 1},
                                  keys.GetCallback());
  ASSERT_EQ(keys.Get<1>(), std::nullopt);
  const auto& accounts = keys.Get<0>();
  ASSERT_TRUE(accounts);
  ASSERT_EQ(accounts->size(), 2u);
  EXPECT_EQ(base::HexEncodeLower(base::span(accounts->at(0)->fvk).first(12u)),
            "7648764a4567b7165410bc31");
  EXPECT_EQ(accounts->at(0)->spending_key.size(), 32u);

  // Same keys and receivers as derived in the browser.
  auto root = HDKeyZip32::GenerateFromSeed(seed);
  ASSERT_TRUE(root);
  root = root->DeriveHardenedChild(kZip32Purpose);
  ASSERT_TRUE(root);
  root = root->DeriveHardenedChild(static_cast<uint32_t>(mojom::CoinType::ZEC));
  ASSERT_TRUE(root);
  for (uint32_t account : {0u, 1u}) {
    SCOPED_TRACE(account);
    auto native = root->DeriveHardenedChild(account);
    ASSERT_TRUE(native);
    const auto& derived = *accounts->at(account);
    EXPECT_EQ(derived.account, account);
    EXPECT_EQ(derived.fvk, base::ToVector(native->GetFullViewKey()));
    EXPECT_EQ(derived.spending_key, base::ToVector(native->GetSpendingKey()));
    EXPECT_EQ(derived.external_address,
              base::ToVector(*native->GetDiversifiedAddress(
                  0, OrchardAddressKind::External)));
    EXPECT_EQ(derived.internal_address,
              base::ToVector(*native->GetDiversifiedAddress(
                  0, OrchardAddressKind::Internal)));
  }

  auto memory_contains = [&](base::span<const uint8_t> bytes) {
    base::ListValue pattern;
    for (uint8_t byte : bytes) {
      pattern.Append(byte);
    }
    return content::EvalJs(
               host_web_contents(),
               content::JsReplace("zcashCoreMemoryContainsForTesting($1)",
                                  std::move(pattern)))
        .ExtractBool();
  };
  // The probe itself works: it finds a message from the core's data segment
  // (secret.rs).
  EXPECT_TRUE(
      memory_contains(base::byte_span_from_cstring("secret too large")));
  EXPECT_FALSE(memory_contains(seed)) << "seed left in the core's memory";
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
  client()->Finalize(proven.Get<0>()->proven_tx, {*signature}, {},
                     extracted.GetCallback());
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
  client()->Finalize(tampered, {*signature}, {}, rejected.GetCallback());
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

  // The client fails the call unless the page wiped the key.
  const auto sk =
      FromHex<kOrchardSpendingKeySize>(td::kV6OrchardToTransparentSk);
  ExtractedFuture extracted;
  client()->Finalize(proven.Get<0>()->proven_tx, {}, sk,
                     extracted.GetCallback());
  ASSERT_EQ(extracted.Get<1>(), std::nullopt);
  auto tx = FromMojomExtractedTransaction(*extracted.Get<0>());
  ASSERT_TRUE(tx);
  EXPECT_EQ("", orchard::VerifyZCashTransactionForTesting(tx->raw_tx, {}));

  // Without the key the shielded spends can't be signed.
  ExtractedFuture unsigned_tx;
  client()->Finalize(proven.Get<0>()->proven_tx, {}, {},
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
  client()->Finalize(proven.Get<0>()->proven_tx, {*signature}, {},
                     extracted.GetCallback());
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

namespace {

using StorageFuture = base::test::TestFuture<
    base::expected<OrchardStorage::Result, OrchardStorage::Error>>;
using WitnessFuture = base::test::TestFuture<
    base::expected<std::vector<OrchardInput>, OrchardStorage::Error>>;

constexpr uint32_t kFirstBlock = 1000;
constexpr uint32_t kLeavesPerBlock = 5;
constexpr uint32_t kLeaves = 60;

uint32_t BlockOf(uint32_t position) {
  return kFirstBlock + position / kLeavesPerBlock;
}

bool IsMarked(uint32_t position) {
  return position % 3 == 1;
}

bool EndsBlock(uint32_t position) {
  return position % kLeavesPerBlock == kLeavesPerBlock - 1;
}

// One scan result inserting leaves [start, end), in both encodings.
OrchardBlockScanner::Result CoreScanResult(uint32_t start, uint32_t end) {
  OrchardBlockScanner::Result result;
  result.orchard = OrchardBlockScanner::PoolResult(
      {}, {}, nullptr, BlockOf(end - 1), std::string(64, '0'));
  auto request = mojom::ZCashCoreTreeInsertRequest::New();
  request->start_position = start;
  for (uint32_t i = start; i < end; ++i) {
    request->commitments.push_back(mojom::ZCashCoreCommitment::New(
        base::ToVector(orchard::CreateMockCommitmentValue(i, 1)), IsMarked(i),
        EndsBlock(i), EndsBlock(i) ? BlockOf(i) : 0));
  }
  result.orchard.core_insert_request = std::move(request);
  return result;
}

OrchardBlockScanner::Result NativeScanResult(uint32_t start, uint32_t end) {
  auto builder = orchard::CreateTestingDecodedBundleBuilder();
  OrchardTreeState tree_state;
  tree_state.block_height = BlockOf(start);
  tree_state.tree_size = start;
  builder->SetPriorTreeState(std::move(tree_state));
  for (uint32_t i = start; i < end; ++i) {
    builder->AddCommitment(OrchardCommitment(
        orchard::CreateMockCommitmentValue(i, 1), IsMarked(i),
        EndsBlock(i) ? std::optional<uint32_t>(BlockOf(i)) : std::nullopt));
  }
  OrchardBlockScanner::Result result;
  result.orchard = OrchardBlockScanner::PoolResult(
      {}, {}, builder->Complete(), BlockOf(end - 1), std::string(64, '0'));
  return result;
}

std::vector<OrchardInput> MarkedInputs() {
  std::vector<OrchardInput> inputs;
  for (uint32_t i = 0; i < kLeaves; ++i) {
    if (IsMarked(i)) {
      auto& input = inputs.emplace_back();
      input.note.orchard_commitment_tree_position = i;
    }
  }
  return inputs;
}

}  // namespace

// Live: the core reaches storage through ZCashShardStore. Snapshot: it gets
// the records with each call and returns its writes, as on iOS.
class ZCashCoreShardTreeBrowserTest : public ZCashCoreBrowserTest,
                                      public testing::WithParamInterface<bool> {
};

INSTANTIATE_TEST_SUITE_P(,
                         ZCashCoreShardTreeBrowserTest,
                         testing::Bool(),
                         [](const testing::TestParamInfo<bool>& info) {
                           return info.param ? "Snapshot" : "Live";
                         });

// The shard tree run by the wasm core over the browser's storage gives the
// same witnesses as the in-process tree, after inserts in several batches and
// after a rewind.
IN_PROC_BROWSER_TEST_P(ZCashCoreShardTreeBrowserTest, ShardTreeMatchesNative) {
  ASSERT_TRUE(client());
  auto* zcash =
      BraveWalletServiceFactory::GetServiceForContext(browser()->GetProfile())
          ->GetZcashWalletService();
  auto* runner = zcash->core_tree_runner_for_testing();
  ASSERT_TRUE(runner);
  runner->set_snapshot_mode_for_testing(GetParam());
  auto& core_state = zcash->sync_state_for_testing();

  base::ScopedAllowBlockingForTesting allow_blocking;
  base::ScopedTempDir temp_dir;
  ASSERT_TRUE(temp_dir.CreateUniqueTempDir());
  OrchardSyncState::SequenceBound native_state(
      OrchardSyncState::CreateSyncStateSequence(),
      OrchardSyncState::CreateSyncState(temp_dir.GetPath()));

  auto account_id = MakeIndexBasedAccountId(mojom::CoinType::ZEC,
                                            mojom::KeyringId::kZCashMainnet,
                                            mojom::AccountKind::kDerived, 0);
  for (auto* state : {&core_state, &native_state}) {
    StorageFuture registered;
    state->AsyncCall(&OrchardSyncState::RegisterAccount)
        .WithArgs(account_id.Clone(), uint64_t{kFirstBlock - 1})
        .Then(registered.GetCallback());
    ASSERT_TRUE(registered.Get().has_value())
        << registered.Get().error().message;
  }

  for (auto [start, end] :
       {std::pair{0u, 20u}, std::pair{20u, 35u}, std::pair{35u, kLeaves}}) {
    StorageFuture core_applied;
    runner->ApplyScanResults(account_id.Clone(), CoreScanResult(start, end),
                             core_applied.GetCallback());
    ASSERT_TRUE(core_applied.Get().has_value())
        << core_applied.Get().error().message;
    StorageFuture native_applied;
    native_state.AsyncCall(&OrchardSyncState::ApplyScanResults)
        .WithArgs(account_id.Clone(), NativeScanResult(start, end))
        .Then(native_applied.GetCallback());
    ASSERT_TRUE(native_applied.Get().has_value());
  }

  // Core and native agree: both fail, or both give the same witnesses.
  auto expect_same_witnesses = [&](uint32_t checkpoint) -> bool {
    SCOPED_TRACE(checkpoint);
    std::vector<OrchardInput> inputs;
    for (auto& input : MarkedInputs()) {
      if (input.note.orchard_commitment_tree_position <
          (checkpoint - kFirstBlock + 1) * kLeavesPerBlock) {
        inputs.push_back(std::move(input));
      }
    }
    WitnessFuture core_witness;
    runner->CalculateWitness(OrchardPool::kOrchard, account_id.Clone(), inputs,
                             checkpoint, core_witness.GetCallback());
    WitnessFuture native_witness;
    native_state.AsyncCall(&OrchardSyncState::CalculateWitnessForCheckpoint)
        .WithArgs(OrchardPool::kOrchard, account_id.Clone(), inputs, checkpoint)
        .Then(native_witness.GetCallback());
    EXPECT_EQ(core_witness.Get().has_value(), native_witness.Get().has_value());
    if (!core_witness.Get().has_value() || !native_witness.Get().has_value()) {
      return false;
    }
    EXPECT_EQ(core_witness.Get()->size(), inputs.size());
    for (size_t i = 0; i < inputs.size(); ++i) {
      EXPECT_TRUE(core_witness.Get()->at(i).witness);
      EXPECT_EQ(core_witness.Get()->at(i).witness,
                native_witness.Get()->at(i).witness);
    }
    return true;
  };
  EXPECT_TRUE(expect_same_witnesses(BlockOf(kLeaves - 1)));
  EXPECT_TRUE(expect_same_witnesses(BlockOf(29)));

  // Rewind both to an earlier block.
  const uint32_t rewind_to = BlockOf(24);
  StorageFuture core_rewound;
  runner->Rewind(account_id.Clone(), rewind_to, std::string(64, '0'),
                 core_rewound.GetCallback());
  ASSERT_TRUE(core_rewound.Get().has_value())
      << core_rewound.Get().error().message;
  StorageFuture native_rewound;
  native_state.AsyncCall(&OrchardSyncState::Rewind)
      .WithArgs(account_id.Clone(), rewind_to, std::string(64, '0'))
      .Then(native_rewound.GetCallback());
  ASSERT_TRUE(native_rewound.Get().has_value());
  // The rewind checkpoint itself is kept, as are earlier ones.
  EXPECT_TRUE(expect_same_witnesses(rewind_to));
  EXPECT_TRUE(expect_same_witnesses(BlockOf(19)));
  // Later checkpoints are gone from both.
  EXPECT_FALSE(expect_same_witnesses(BlockOf(kLeaves - 1)));
}

// Compact blocks decoded by the wasm core give the same notes and spends as
// the in-process scanner (real Ironwood testnet block 4192915, one action
// belongs to the wallet).
class ZCashCoreIronwoodBrowserTest : public ZCashCoreBrowserTest {
 public:
  ZCashCoreIronwoodBrowserTest() {
    ironwood_.InitAndEnableFeatureWithParameters(
        features::kBraveWalletZCashFeature,
        {{"zcash_shielded_transactions_enabled", "true"},
         {"zcash_ironwood_enabled", "true"}});
  }

 private:
  base::test::ScopedFeatureList ironwood_;
};

// After unlock the keyring gets its Orchard keys from the wasm core.
IN_PROC_BROWSER_TEST_F(ZCashCoreIronwoodBrowserTest, KeyringKeysFromCore) {
  ASSERT_TRUE(client());
  auto* keyring_service =
      BraveWalletServiceFactory::GetServiceForContext(browser()->GetProfile())
          ->keyring_service();
  ASSERT_TRUE(keyring_service->RestoreWalletSync(kMnemonicDripCaution,
                                                 kTestWalletPassword, false));
  auto account = AccountUtils(keyring_service)
                     .EnsureAccount(mojom::KeyringId::kZCashMainnet, 0);
  ASSERT_TRUE(account);

  // A call queued after the derivation replies after it.
  FeeFuture fee;
  client()->CalculateFee(TransparentShape(), fee.GetCallback());
  ASSERT_TRUE(fee.Wait());

  auto seed = bip39::MnemonicToSeed(kMnemonicDripCaution, "");
  ASSERT_TRUE(seed);
  auto native = HDKeyZip32::GenerateFromSeed(*seed);
  ASSERT_TRUE(native);
  native = native->DeriveHardenedChild(kZip32Purpose);
  ASSERT_TRUE(native);
  native =
      native->DeriveHardenedChild(static_cast<uint32_t>(mojom::CoinType::ZEC));
  ASSERT_TRUE(native);
  native = native->DeriveHardenedChild(0);
  ASSERT_TRUE(native);
  EXPECT_EQ(keyring_service->GetOrchardFullViewKey(account->account_id),
            native->GetFullViewKey());
  EXPECT_EQ(keyring_service->GetOrchardRawBytes(
                account->account_id, mojom::ZCashKeyId::New(0, 0, 0)),
            native->GetDiversifiedAddress(0, OrchardAddressKind::External));
  EXPECT_TRUE(keyring_service->GetZCashAccountInfo(account->account_id)
                  ->unified_address);
}

IN_PROC_BROWSER_TEST_F(ZCashCoreIronwoodBrowserTest, DecodeMatchesNative) {
  ASSERT_TRUE(client());

  // Testnet account 0 viewing key, derived by the core.
  auto seed = bip39::MnemonicToSeed(
      "excuse youth title hurt fancy senior olympic coach number spray "
      "predict before shrug obvious game winner hurry tray load trap garbage "
      "comic else degree",
      "");
  ASSERT_TRUE(seed);
  base::test::TestFuture<
      std::optional<std::vector<mojom::ZCashCoreOrchardAccountKeysPtr>>,
      const std::optional<std::string>&>
      keys;
  client()->DeriveOrchardAccounts(*seed, /*testnet=*/true, {0},
                                  keys.GetCallback());
  ASSERT_TRUE(keys.Get<0>());
  OrchardFullViewKey fvk;
  base::span(fvk).copy_from(keys.Get<0>()->at(0)->fvk);

  auto make_blocks = [] {
    auto block = zcash::mojom::CompactBlock::New();
    block->height = 4192915u;
    block->hash = {0xaa, 0xbb};
    auto tx = zcash::mojom::CompactTx::New();
    auto add = [&tx](const char* nf, const char* cmx, const char* epk,
                     const char* ct) {
      auto action = zcash::mojom::CompactOrchardAction::New();
      action->nullifier = *PrefixedHexStringToBytes(nf);
      action->cmx = *PrefixedHexStringToBytes(cmx);
      action->ephemeral_key = *PrefixedHexStringToBytes(epk);
      action->ciphertext = *PrefixedHexStringToBytes(ct);
      tx->ironwood_actions.push_back(std::move(action));
    };
    add("0x1a178bf08e4cdef63c605e088c4cc9fd88309c082d96158d6c0e3fef5b58af1a",
        "0x9572a165af118d1e2e357ae47029693abd8c84f9ae18c42677b5c829e36c8d19",
        "0xed27be986554a51f0c131f39df6719fb37ed666f991a7cae4a5bd718e20a7211",
        "0xc4265db4374f155391318fd2a12209e70f7769e4d5737ed5e58d9bd0215138d6f5"
        "f5c16651d375f14b824d1ec6657f29cc2fc359");
    add("0x953e4d93616329aa37e22f822add2390245005a21ff6f8ccc450b8b5e1d7c729",
        "0xbae31185b14c5e960e759a53e5065e8a2dc1afcbd0c86add7b365b4a6e9dbd10",
        "0xf09c4747b6b12d8b944102b0a464c0779a5521702f50fa2964d931684fe80520",
        "0x722ca2af84867ab2ba800d35cf7c9487730138a0713431bf7ada7cf6ad7fd21a8e"
        "f82ec28dd977916208aae518b6592c06e04db0");
    block->vtx.push_back(std::move(tx));
    std::vector<zcash::mojom::CompactBlockPtr> blocks;
    blocks.push_back(std::move(block));
    return blocks;
  };

  using ScanFuture =
      base::test::TestFuture<base::expected<OrchardBlockScanner::Result,
                                            OrchardBlockScanner::ErrorCode>>;
  ZCashShieldSyncService::OrchardBlockScannerProxy core_scanner(fvk, client());
  ScanFuture core_scan;
  core_scanner.ScanBlocks(OrchardTreeState(), OrchardTreeState(), make_blocks(),
                          core_scan.GetCallback());
  ZCashShieldSyncService::OrchardBlockScannerProxy native_scanner(fvk);
  ScanFuture native_scan;
  native_scanner.ScanBlocks(OrchardTreeState(), OrchardTreeState(),
                            make_blocks(), native_scan.GetCallback());

  ASSERT_TRUE(core_scan.Get().has_value());
  ASSERT_TRUE(native_scan.Get().has_value());
  const auto& core_ironwood = core_scan.Get()->ironwood;
  const auto& native_ironwood = native_scan.Get()->ironwood;
  ASSERT_TRUE(core_ironwood);
  ASSERT_TRUE(native_ironwood);
  ASSERT_EQ(core_ironwood->discovered_notes.size(), 1u);
  EXPECT_EQ(core_ironwood->discovered_notes, native_ironwood->discovered_notes);
  EXPECT_EQ(core_ironwood->discovered_notes[0].amount, 100000000u);
  EXPECT_EQ(core_ironwood->found_spends.size(),
            native_ironwood->found_spends.size());
  EXPECT_EQ(core_ironwood->latest_scanned_block_id, 4192915u);
  EXPECT_EQ(core_ironwood->latest_scanned_block_hash, "0xaabb");
  // Commitments go to the tree through the core.
  ASSERT_TRUE(core_ironwood->core_insert_request);
  EXPECT_EQ(core_ironwood->core_insert_request->commitments.size(), 2u);
  EXPECT_TRUE(core_ironwood->core_insert_request->commitments[1]->checkpoint);
  EXPECT_FALSE(core_ironwood->scanned_blocks);
  EXPECT_TRUE(core_scan.Get()->orchard.discovered_notes.empty());
}

}  // namespace brave_wallet
