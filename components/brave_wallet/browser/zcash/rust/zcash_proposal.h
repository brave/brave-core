// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_RUST_ZCASH_PROPOSAL_H_
#define BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_RUST_ZCASH_PROPOSAL_H_

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "base/types/expected.h"
#include "brave/components/brave_wallet/common/zcash_utils.h"

namespace brave_wallet::orchard {

enum class ZCashProposalPool : uint8_t {
  kTransparent = 0,
  kOrchard = 1,
  kIronwood = 2,
};

// Spendable funds and payment intent for input selection.
struct ZCashProposeRequest {
  struct Note {
    uint32_t id = 0;
    ZCashProposalPool pool = ZCashProposalPool::kOrchard;
    OrchardNote note;
  };

  struct Utxo {
    Utxo();
    ~Utxo();
    Utxo(const Utxo&);
    Utxo& operator=(const Utxo&);

    std::array<uint8_t, 32> txid{};
    uint32_t index = 0;
    uint64_t value = 0;
    std::vector<uint8_t> script_pubkey;
    uint32_t mined_height = 0;
  };

  ZCashProposeRequest();
  ~ZCashProposeRequest();
  ZCashProposeRequest(const ZCashProposeRequest&);
  ZCashProposeRequest& operator=(const ZCashProposeRequest&);

  bool is_testnet = false;
  uint32_t target_height = 0;
  uint32_t anchor_height = 0;
  OrchardFullViewKey fvk{};
  // Funds are only spent from this pool.
  ZCashProposalPool source_pool = ZCashProposalPool::kTransparent;
  // Transparent script pubkey or raw Orchard receiver.
  std::variant<std::vector<uint8_t>, OrchardAddrRawPart> recipient;
  // Everything is spent when unset.
  std::optional<uint64_t> amount;
  std::optional<OrchardMemo> memo;
  std::vector<Note> notes;
  std::vector<Utxo> utxos;
};

struct ZCashProposal {
  struct Change {
    ZCashProposalPool pool = ZCashProposalPool::kTransparent;
    uint64_t value = 0;
  };

  ZCashProposal();
  ~ZCashProposal();
  ZCashProposal(const ZCashProposal&);
  ZCashProposal& operator=(const ZCashProposal&);

  uint64_t fee = 0;
  // `ZCashProposeRequest::Note::id`s of the selected notes.
  std::vector<uint32_t> note_ids;
  // Indices into `ZCashProposeRequest::utxos`.
  std::vector<uint32_t> utxo_indices;
  ZCashProposalPool payment_pool = ZCashProposalPool::kTransparent;
  uint64_t payment_value = 0;
  std::vector<Change> change;
  // Ironwood bundle padding the fee was computed for.
  std::optional<uint8_t> ironwood_min_actions;
};

// Selects inputs and computes fee and change with zcash_client_backend's
// GreedyInputSelector and ZIP 317 change strategy.
base::expected<ZCashProposal, std::string> ProposeZCashTransaction(
    const ZCashProposeRequest& request);

}  // namespace brave_wallet::orchard

#endif  // BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_RUST_ZCASH_PROPOSAL_H_
