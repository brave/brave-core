// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_RUST_ZCASH_PROVEN_TRANSACTION_H_
#define BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_RUST_ZCASH_PROVEN_TRANSACTION_H_

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/types/expected.h"
#include "brave/components/brave_wallet/common/zcash_utils.h"

namespace brave_wallet::orchard {

// Everything needed to build a v5/v6 transaction with librustzcash.
struct ZCashTxBuildRequest {
  struct TransparentInput {
    TransparentInput();
    ~TransparentInput();
    TransparentInput(const TransparentInput&);
    TransparentInput& operator=(const TransparentInput&);

    std::array<uint8_t, 32> txid{};
    uint32_t index = 0;
    uint64_t value = 0;
    std::vector<uint8_t> script_pubkey;
    // Compressed secp256k1 public key controlling the coin.
    std::vector<uint8_t> pubkey;
  };

  struct TransparentOutput {
    TransparentOutput();
    ~TransparentOutput();
    TransparentOutput(const TransparentOutput&);
    TransparentOutput& operator=(const TransparentOutput&);

    std::vector<uint8_t> script_pubkey;
    uint64_t value = 0;
  };

  struct Pool {
    Pool();
    ~Pool();
    Pool(const Pool&);
    Pool& operator=(const Pool&);

    // Commitment tree frontier at the anchor height. Inputs must carry
    // witnesses rooted at the same anchor.
    std::vector<uint8_t> tree_state;
    std::vector<OrchardInput> inputs;
    std::vector<OrchardOutput> outputs;
  };

  ZCashTxBuildRequest();
  ~ZCashTxBuildRequest();
  ZCashTxBuildRequest(const ZCashTxBuildRequest&);
  ZCashTxBuildRequest& operator=(const ZCashTxBuildRequest&);

  bool is_testnet = false;
  uint32_t target_height = 0;
  uint32_t expiry_height = 0;
  uint32_t lock_time = 0;
  // Branch id reported by lightwalletd. Building fails if it doesn't match the
  // branch active at `target_height`.
  uint32_t consensus_branch_id = 0;
  bool is_v6 = true;
  uint64_t fee = 0;
  OrchardFullViewKey fvk{};
  std::vector<TransparentInput> transparent_inputs;
  std::vector<TransparentOutput> transparent_outputs;
  Pool orchard;
  Pool ironwood;
};

struct ZCashExtractedTransaction {
  ZCashExtractedTransaction();
  ~ZCashExtractedTransaction();
  ZCashExtractedTransaction(const ZCashExtractedTransaction&);
  ZCashExtractedTransaction& operator=(const ZCashExtractedTransaction&);

  std::vector<uint8_t> raw_tx;
  // Internal (little-endian) byte order.
  std::array<uint8_t, kZCashDigestSize> txid{};
};

// Spend/output counts of a v6 transaction for ZIP 317 fee estimation.
struct Zip317FeeShape {
  uint32_t transparent_inputs = 0;
  uint32_t transparent_outputs = 0;
  uint32_t orchard_spends = 0;
  uint32_t orchard_outputs = 0;
  uint32_t ironwood_spends = 0;
  uint32_t ironwood_outputs = 0;
};

// Returns the ZIP 317 conventional fee computed by librustzcash, counting
// actions the same way the transaction builder pads them.
std::optional<uint64_t> CalculateZip317Fee(const Zip317FeeShape& shape);

// A built and proven transaction waiting for signatures. Transparent inputs
// are signed by the caller over `GetTransparentSighashes()`; Orchard spends are
// signed in `Finalize()`. All methods are synchronous and CPU heavy.
class ZCashProvenTransaction {
 public:
  virtual ~ZCashProvenTransaction() = default;

  // `rng_seed_for_testing` makes proofs and signatures deterministic. Tests
  // only.
  static base::expected<std::unique_ptr<ZCashProvenTransaction>, std::string>
  Create(const ZCashTxBuildRequest& request,
         std::optional<uint64_t> rng_seed_for_testing = std::nullopt);

  virtual base::expected<std::vector<std::array<uint8_t, kZCashDigestSize>>,
                         std::string>
  GetTransparentSighashes() const = 0;

  // `transparent_signatures` are DER encoded, one per transparent input in
  // order. `orchard_sk` is required when the transaction spends shielded
  // notes.
  virtual base::expected<ZCashExtractedTransaction, std::string> Finalize(
      const std::vector<std::vector<uint8_t>>& transparent_signatures,
      const std::optional<OrchardSpendingKey>& orchard_sk) const = 0;
};

}  // namespace brave_wallet::orchard

#endif  // BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_RUST_ZCASH_PROVEN_TRANSACTION_H_
