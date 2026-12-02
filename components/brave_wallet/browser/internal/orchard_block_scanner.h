/* Copyright (c) 2024 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_INTERNAL_ORCHARD_BLOCK_SCANNER_H_
#define BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_INTERNAL_ORCHARD_BLOCK_SCANNER_H_

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/types/expected.h"
#include "base/types/optional_ref.h"
#include "brave/components/brave_wallet/browser/internal/orchard_block_scanner.h"
#include "brave/components/brave_wallet/browser/zcash/rust/orchard_decoded_blocks_bundle.h"
#include "brave/components/brave_wallet/common/zcash_core.mojom.h"
#include "brave/components/brave_wallet/common/zcash_utils.h"
#include "brave/components/services/brave_wallet/public/mojom/zcash_decoder.mojom.h"

namespace brave_wallet {

// Scans a bunch of blocks with the provided full view key to find
// spendable notes related to the account.
class OrchardBlockScanner {
 public:
  enum class ErrorCode { kInputError, kDiscoveredNotesError, kDecoderError };

  struct PoolResult {
    PoolResult();
    PoolResult(
        std::vector<OrchardNote> discovered_notes,
        std::vector<OrchardNoteSpend> spent_notes,
        std::unique_ptr<orchard::OrchardDecodedBlocksBundle> scanned_blocks,
        uint32_t latest_scanned_block_id,
        const std::string& latest_scanned_block_hash);
    PoolResult(const PoolResult&) = delete;
    PoolResult& operator=(const PoolResult&) = delete;
    PoolResult(PoolResult&&);
    PoolResult& operator=(PoolResult&&);
    ~PoolResult();

    // New notes have been discovered.
    std::vector<OrchardNote> discovered_notes;
    // Nullifiers for the previously discovered notes.
    std::vector<OrchardNoteSpend> found_spends;
    // Decoded blocks bundle to be inserted in the shard tree.
    std::unique_ptr<orchard::OrchardDecodedBlocksBundle> scanned_blocks;
    // Instead of `scanned_blocks` when decoded by the wasm core: the
    // commitments to insert into the shard tree through the core.
    mojom::ZCashCoreTreeInsertRequestPtr core_insert_request;
    // Latest scanned block height.
    uint32_t latest_scanned_block_id;
    // Latest scanned block hash.
    std::string latest_scanned_block_hash;
  };

  struct Result {
    Result();
    Result(const Result&) = delete;
    Result& operator=(const Result&) = delete;
    Result(Result&&);
    Result& operator=(Result&&);
    ~Result();

    PoolResult orchard;
    std::optional<PoolResult> ironwood;
  };

  explicit OrchardBlockScanner(const OrchardFullViewKey& full_view_key);
  virtual ~OrchardBlockScanner();

  // Wasm core decoding: the request decoding `pool`'s actions of `blocks`,
  // or null if the blocks are malformed.
  static mojom::ZCashCoreDecodeRequestPtr MakeCoreDecodeRequest(
      const OrchardFullViewKey& full_view_key,
      const OrchardTreeState& tree_state,
      const std::vector<zcash::mojom::CompactBlockPtr>& blocks,
      OrchardPool pool);
  // Builds the pool result from the core's decode result.
  static base::expected<PoolResult, ErrorCode> PoolResultFromCore(
      const mojom::ZCashCoreDecodeResult& decoded,
      const OrchardTreeState& tree_state,
      const std::vector<zcash::mojom::CompactBlockPtr>& blocks,
      OrchardPool pool);

  // Scans blocks to find incoming notes related to fvk.
  // Also checks whether existing notes were spent.
  virtual base::expected<Result, OrchardBlockScanner::ErrorCode> ScanBlocks(
      const OrchardTreeState& orchard_tree_state,
      const std::vector<zcash::mojom::CompactBlockPtr>& blocks,
      base::optional_ref<const OrchardTreeState> ironwood_tree_state);

 private:
  OrchardFullViewKey fvk_;
};

}  // namespace brave_wallet

#endif  // BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_INTERNAL_ORCHARD_BLOCK_SCANNER_H_
