/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

// Cardano RPC structures.

// https://docs.blockfrost.io/#tag/cardano--blocks/GET/blocks/latest
dictionary Block {
  // uint32_t
  required DOMString height;

  // uint64_t
  required DOMString slot;

  // uint32_t
  required DOMString epoch;
};

// https://docs.blockfrost.io/#tag/cardano--epochs/GET/epochs/latest/parameters
dictionary EpochParameters {
  // uint64_t
  required DOMString min_fee_a;

  // uint64_t
  required DOMString min_fee_b;

  // uint64_t
  required DOMString coins_per_utxo_size;
};


// https://docs.blockfrost.io/#tag/cardano--addresses/GET/addresses/%7Baddress%7D/utxos
dictionary UnspentOutputAsset {
  required DOMString unit;
  required DOMString quantity;
};

// https://docs.blockfrost.io/#tag/cardano--addresses/GET/addresses/%7Baddress%7D/utxos
dictionary UnspentOutput {
  required DOMString tx_hash;

  // uint32_t
  required DOMString output_index;

  required sequence<UnspentOutputAsset> amount;
};

// https://docs.blockfrost.io/#tag/cardano--transactions/GET/txs/{hash}
dictionary Transaction {
  required DOMString hash;
};

// https://docs.blockfrost.io/#tag/cardano--assets/GET/assets/%7Basset%7D
dictionary AssetMetadata {
  required DOMString name;
  required DOMString ticker;
  required long decimals;
};

// https://docs.blockfrost.io/#tag/cardano--assets/GET/assets/%7Basset%7D
dictionary Asset {
  required DOMString asset;
  required AssetMetadata metadata;
};

// The `interface` and `partial interface Browser` below are required by
// `json_schema_compiler`, which doesn't support types-only WebIDL schemas yet
// (see the "shared types" TODO in `IDLSchema.process()` in
// `tools/json_schema_compiler/web_idl_schema.py`).
interface CardanoRpc {};

partial interface Browser {
  static attribute CardanoRpc cardanoRpc;
};
