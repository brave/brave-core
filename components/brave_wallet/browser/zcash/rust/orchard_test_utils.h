// Copyright (c) 2024 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_RUST_ORCHARD_TEST_UTILS_H_
#define BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_RUST_ORCHARD_TEST_UTILS_H_

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "base/containers/span.h"
#include "brave/components/brave_wallet/browser/internal/orchard_storage/orchard_shard_tree_types.h"
#include "brave/components/brave_wallet/common/zcash_utils.h"

namespace brave_wallet::orchard {

class OrchardDecodedBlocksBundle;

// Builder is used in tests to create OrchardDecodedBlocksBundle with mocked
// commitments
class TestingDecodedBundleBuilder {
 public:
  TestingDecodedBundleBuilder() = default;
  virtual ~TestingDecodedBundleBuilder() = default;
  virtual void AddCommitment(::brave_wallet::OrchardCommitment commitment) = 0;
  virtual void SetPriorTreeState(
      ::brave_wallet::OrchardTreeState tree_state) = 0;
  virtual std::unique_ptr<OrchardDecodedBlocksBundle> Complete() = 0;
};

std::unique_ptr<TestingDecodedBundleBuilder>
CreateTestingDecodedBundleBuilder();

OrchardCommitmentValue CreateMockCommitmentValue(uint32_t position,
                                                 uint32_t rseed);

// Parses a serialized Orchard/Ironwood bundle and verifies its Halo2 proof,
// binding and spend authorization signatures against `sighash`. Returns an
// empty string on success, otherwise an error description.
std::string VerifyOrchardBundleForTesting(
    base::span<const uint8_t> raw_bundle,
    base::span<const uint8_t, kZCashDigestSize> sighash,
    OrchardPool pool,
    bool is_v6_transaction);

struct TransparentPrevoutForTesting {
  std::array<uint8_t, 32> txid = {};
  uint32_t index = 0;
  uint64_t amount = 0;
  std::vector<uint8_t> script_pubkey;
};

// Parses a serialized v5/v6 transaction with upstream zcash_primitives
// (checking that it round-trips), recomputes its shielded signature hash and
// verifies the proofs and signatures of its Orchard/Ironwood bundles.
// `prevouts` must contain the outputs spent by the transparent inputs (matched
// by outpoint; extra entries are ignored).
// Returns an empty string on success, otherwise an error description.
std::string VerifyZCashTransactionForTesting(
    base::span<const uint8_t> raw_tx,
    const std::vector<TransparentPrevoutForTesting>& prevouts);

}  // namespace brave_wallet::orchard

#endif  // BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_RUST_ORCHARD_TEST_UTILS_H_
