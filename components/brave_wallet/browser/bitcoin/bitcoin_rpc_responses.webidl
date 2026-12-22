/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

// Bitcoin RPC structures.
dictionary TransactionStatus {
  required boolean confirmed;
};

dictionary Transaction {
  required DOMString txid;
  required TransactionStatus status;
};

dictionary AddressChainStats {
  // uint32_t
  required DOMString tx_count;
  // uint64_t
  required DOMString funded_txo_sum;
  // uint64_t
  required DOMString spent_txo_sum;
};

dictionary AddressStats {
  required DOMString address;
  required AddressChainStats chain_stats;
  required AddressChainStats mempool_stats;
};

dictionary UnspentOutputStatus {
  required boolean confirmed;
};

dictionary UnspentOutput {
  required DOMString txid;
  // uint32_t
  required DOMString vout;
  // uint64_t
  required DOMString value;
  required UnspentOutputStatus status;
};

interface BitcoinRpc {};

partial interface Browser {
  static attribute BitcoinRpc bitcoinRpc;
};
