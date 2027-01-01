/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_WALLET_COMMON_ZCASH_UTILS_H_
#define BRAVE_COMPONENTS_BRAVE_WALLET_COMMON_ZCASH_UTILS_H_

#include <stddef.h>
#include <stdint.h>

#include <array>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/containers/span.h"
#include "base/types/expected.h"
#include "base/values.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"

namespace brave_wallet {

inline constexpr size_t kZCashDigestSize = 32;
inline constexpr size_t kOrchardRawBytesSize = 43;
inline constexpr size_t kOrchardFullViewKeySize = 96;
inline constexpr uint32_t kZip32Purpose = 32u;
inline constexpr uint32_t kTestnetCoinType = 1u;
inline constexpr uint32_t kDefaultZCashBlockHeightDelta = 20;
inline constexpr uint32_t kDefaultTransparentOutputsCount = 2;
inline constexpr uint32_t kGraceActionsCount = 2;
inline constexpr uint64_t kMarginalFee = 5000;
// Parts of compact orchard compact action
// https://github.com/zcash/lightwalletd/blob/6e3816b5834583c492c37ce05b0faaf9fe12c87f/walletrpc/compact_formats.proto#L75
inline constexpr size_t kOrchardNullifierSize = 32u;
inline constexpr size_t kOrchardCmxSize = 32u;
inline constexpr size_t kOrchardEphemeralKeySize = 32u;
inline constexpr size_t kOrchardCipherTextSize = 52u;
inline constexpr size_t kOrchardMemoSize = 512u;
inline constexpr uint64_t kZCashFullAmount =
    std::numeric_limits<uint64_t>::max();
inline constexpr size_t kOrchardShardTreeHashSize = 32u;
inline constexpr uint8_t kOrchardShardSubtreeHeight = 8;
inline constexpr uint8_t kOrchardShardTreeHeight = 32;
inline constexpr uint8_t kOrchardNoteRhoSize = 32;
inline constexpr uint8_t kOrchardNoteRSeedSize = 32;
inline constexpr uint8_t kOrchardSpendingKeySize = 32;
inline constexpr size_t kOrchardCompleteBlockHashSize = 32u;
// Block number where Orchard support was added
inline constexpr size_t kNu5BlockUpdate = 1687104;
// TODO(cypt4): Ironwood (NU6.3) activation heights are provisional.
// Ironwood tree state is supplied only when a batch's last block is at or
// above these heights.
inline constexpr uint32_t kIronwoodActivationHeightMainnet = 3428143;
inline constexpr uint32_t kIronwoodActivationHeightTestnet = 4134000;

inline uint32_t GetIronwoodActivationHeight(const std::string& chain_id) {
  return chain_id == mojom::kZCashTestnet ? kIronwoodActivationHeightTestnet
                                          : kIronwoodActivationHeightMainnet;
}

// NU8 (Bonsai post-quantum transparent) consensus parameters (ZIP-0280,
// ZIP-0273, ZIP-0274, ZIP-0333).
//
// Provenance: branch ID and activation heights are taken from the Zafu
// reference (`rotkonetworks/zafu`: `apps/extension/src/workers/branch-ids.ts`
// `NU8_BRANCH_HEX = '42e13092'` and `packages/zcash-wasm/BUILD_PROVENANCE.md`,
// zakura 7.0.0 final). The ZIP drafts are not yet pinned to a revision here;
// re-verify against the final ZIP text before NU8 activation.
// `kPqReceiverTypecode = 0x04` is PROVISIONAL (Zafu `docs/src/protocol/bonsai.md`:
// "Provisional ZIP 316 typecode 0x04"); do not treat it as final in PR 2.
//
// These constants are landed ahead of their first use (PR 2 consumes the
// typecode/HRPs/sizes, PR 4/5 consume the branch ID and activation heights).
inline constexpr uint32_t kNu8ConsensusBranchId = 0x42e13092u;
inline constexpr uint32_t kNu8ActivationHeightMainnet = 3685000u;
inline constexpr uint32_t kNu8ActivationHeightTestnet = 4726000u;
inline constexpr uint8_t kPqReceiverTypecode = 0x04u;
inline constexpr size_t kBonsaiPublicKeySize = 40u;
inline constexpr size_t kBonsaiSignatureSize = 7812u;
inline constexpr std::string_view kPqTransparentMainnetHRP = "tu";
inline constexpr std::string_view kPqTransparentTestnetHRP = "tutest";

// Returns the locally pinned NU8 activation height for a known Zcash network,
// or `std::nullopt` for any other chain ID (regtest, custom networks, typos)
// instead of silently assuming mainnet.
//
// Consensus decisions (branch ID selection, PQ activation) must use these
// locally pinned parameters plus the locally synced chain height. The
// `LightdInfo` PQ capability flags and `consensusBranchId` reported by a
// lightwalletd server are untrusted hints and may only gate optional RPC
// optimizations.
inline std::optional<uint32_t> GetNu8ActivationHeight(
    const std::string& chain_id) {
  if (chain_id == mojom::kZCashMainnet) {
    return kNu8ActivationHeightMainnet;
  }
  if (chain_id == mojom::kZCashTestnet) {
    return kNu8ActivationHeightTestnet;
  }
  return std::nullopt;
}

using OrchardFullViewKey = std::array<uint8_t, kOrchardFullViewKeySize>;
using OrchardMemo = std::array<uint8_t, kOrchardMemoSize>;
using OrchardAddrRawPart = std::array<uint8_t, kOrchardRawBytesSize>;
using OrchardRho = std::array<uint8_t, kOrchardNoteRhoSize>;
using OrchardRseed = std::array<uint8_t, kOrchardNoteRSeedSize>;
using OrchardMerkleHash = std::array<uint8_t, kOrchardShardTreeHashSize>;
using OrchardNullifier = std::array<uint8_t, kOrchardNullifierSize>;
using OrchardShardRootHash = std::array<uint8_t, kOrchardShardTreeHashSize>;
using OrchardCommitmentValue = std::array<uint8_t, kOrchardCmxSize>;
using OrchardSpendingKey = std::array<uint8_t, kOrchardSpendingKeySize>;

// Reduce current scanning position on this value if reorg is found
// All Zcash network participants basically assume rollbacks longer than 100
// blocks will not occur.
inline constexpr size_t kChainReorgBlockDelta = 150;
// Number of blocks downloaded by a single request.
inline constexpr size_t kScanBatchSize = 10;

// https://zips.z.cash/zip-0316#encoding-of-unified-addresses
enum ZCashAddrType : uint8_t {
  kP2PKH = 0x00,
  kP2PSH = 0x01,
  kSapling = 0x02,
  kOrchard = 0x03,
  kMaxValue = kOrchard
};

// Distinguishes the Orchard-compatible commitment-tree pools. Both pools reuse
// the same shard-tree logic but keep independent trees, notes, nullifiers and
// checkpoints inside OrchardStorage, keyed by this value.
enum class OrchardPool : uint8_t {
  kOrchard = 0,
  kIronwood = 1,
};

enum class OrchardAddressKind {
  // External kind, can be used in account addresses.
  External,
  // Internal "change" address.
  Internal
};

using ParsedAddress = std::pair<ZCashAddrType, std::vector<uint8_t>>;

struct DecodedZCashTransparentAddress {
  DecodedZCashTransparentAddress();
  ~DecodedZCashTransparentAddress();
  DecodedZCashTransparentAddress(const DecodedZCashTransparentAddress& other);
  DecodedZCashTransparentAddress& operator=(
      const DecodedZCashTransparentAddress& other);
  DecodedZCashTransparentAddress(DecodedZCashTransparentAddress&& other);
  DecodedZCashTransparentAddress& operator=(
      DecodedZCashTransparentAddress&& other);

  std::vector<uint8_t> pubkey_hash;
  bool testnet = false;
};

struct OrchardOutput {
  uint64_t value = 0;
  OrchardAddrRawPart addr{};
  std::optional<OrchardMemo> memo;

  bool operator==(const OrchardOutput& other) const = default;

  base::DictValue ToValue() const;
  static std::optional<OrchardOutput> FromValue(const base::DictValue& value);
};

// Describes note nullifier that marks some note as spent.
struct OrchardNoteSpend {
  // Block id where spent nullifier was met.
  uint32_t block_id = 0;
  std::array<uint8_t, kOrchardNullifierSize> nullifier{};

  bool operator==(const OrchardNoteSpend& other) const = default;
};

// Describes spendable note.
// Spendable note contains related position
// in the Orchard commitment tree, amount and data required
// for costructing zk-proof for spending.
struct OrchardNote {
  OrchardAddrRawPart addr{};
  uint32_t block_id = 0;
  OrchardNullifier nullifier{};
  uint64_t amount = 0;
  uint32_t orchard_commitment_tree_position = 0;
  OrchardRho rho{};
  OrchardRseed seed{};
  uint32_t note_version = 0;

  bool operator==(const OrchardNote& other) const = default;
  base::DictValue ToValue() const;
  static std::optional<OrchardNote> FromValue(const base::DictValue& value);
};

// Note witness is a Merkle path in the Orchard commitment tree from the
// note to the tree root according some selected anchor(selected right border in
// the commitment tree).
struct OrchardNoteWitness {
  OrchardNoteWitness();
  ~OrchardNoteWitness();
  OrchardNoteWitness(const OrchardNoteWitness& other);

  uint32_t position = 0;
  std::vector<OrchardMerkleHash> merkle_path;
  bool operator==(const OrchardNoteWitness& other) const = default;
};

// Data required for constructing note spending.
struct OrchardInput {
  OrchardInput();
  ~OrchardInput();
  OrchardInput(const OrchardInput& other);

  OrchardNote note;
  std::optional<OrchardNoteWitness> witness;

  bool operator==(const OrchardInput& other) const = default;
  base::DictValue ToValue() const;
  static std::optional<OrchardInput> FromValue(const base::DictValue& value);
};

// Bundle of Orchard inputs along with keys needed for signing.
struct OrchardSpendsBundle {
  OrchardSpendsBundle();
  ~OrchardSpendsBundle();
  OrchardSpendsBundle(const OrchardSpendsBundle& other);

  OrchardSpendingKey sk{};
  OrchardFullViewKey fvk{};
  std::vector<OrchardInput> inputs;
};

// Validate the full raw receiver encoding independently of wallet policy.
bool ValidateOrchardReceiver(base::span<const uint8_t> receiver);
bool ValidateSaplingReceiver(base::span<const uint8_t> receiver);

base::expected<void, mojom::ZCashAddressError>
ValidateTransparentRecipientAddress(bool testnet, const std::string& addr);

base::expected<void, mojom::ZCashAddressError> ValidateOrchardRecipientAddress(
    bool testnet,
    const std::string& addr);

bool OutputZCashTransparentAddressSupported(const std::string& address,
                                            bool is_testnet);
bool IsUnifiedAddress(std::string_view address);

std::string PubkeyToTransparentAddress(base::span<const uint8_t> pubkey,
                                       bool testnet);

std::optional<std::string> PubkeyHashToTransparentAddress(
    base::span<const uint8_t> pubkey_hash,
    bool is_testnet);

std::optional<DecodedZCashTransparentAddress> DecodeZCashTransparentAddress(
    const std::string& address);

std::optional<std::vector<uint8_t>> ZCashAddressToScriptPubkey(
    const std::string& address,
    bool testnet);

std::optional<std::string> GetMergedUnifiedAddress(
    const std::vector<ParsedAddress>& parts,
    bool is_testnet);

std::optional<std::string> GetOrchardUnifiedAddress(
    base::span<const uint8_t> orchard_part,
    bool is_testnet);

std::optional<OrchardAddrRawPart> GetOrchardRawBytes(
    std::string_view unified_address,
    bool is_testnet);

std::optional<std::vector<uint8_t>> GetTransparentRawBytes(
    std::string_view unified_address,
    bool is_testnet);

// Validates the whole Unified Address before returning its receivers.
// The wallet requires an Orchard receiver, which is last in a successful
// result.
base::expected<std::vector<ParsedAddress>, mojom::ZCashAddressError>
ParseZCashUnifiedAddress(std::string_view unified_address, bool is_testnet);

// Returns the transparent address of the P2PKH receiver from receivers
// returned by ParseZCashUnifiedAddress. P2SH receivers are not supported.
base::expected<std::string, mojom::ZCashAddressError>
GetTransparentReceiverAddress(base::span<const ParsedAddress> receivers,
                              bool is_testnet);

std::optional<std::string> ExtractTransparentPart(
    std::string_view unified_address,
    bool is_testnet);

std::optional<std::string> ExtractOrchardPart(
    const std::string& unified_address,
    bool is_testnet);

std::optional<OrchardMemo> ToOrchardMemo(
    const std::optional<std::vector<uint8_t>>& input);

std::optional<std::vector<uint8_t>> OrchardMemoToVec(
    const std::optional<OrchardMemo>& memo);

// Converts 000000000049900203ce1cba81a36d29390ea40fc78cf4799e8139b96f3a8114 to
// 0x14813a6fb939819e79f48cc70fa40e39296da381ba1cce030290490000000000
std::optional<std::string> RevertHex(const std::string& hex);

}  // namespace brave_wallet

#endif  // BRAVE_COMPONENTS_BRAVE_WALLET_COMMON_ZCASH_UTILS_H_
