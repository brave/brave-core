/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

// Schema for json_rpc_responses.
dictionary Error {
  required long code;
  DOMString message;
};

dictionary RPCResponse {
  required any jsonrpc;
  required any id;
  any result;
  Error error;
};

dictionary EthGetFeeHistoryResult {
  required sequence<any> baseFeePerGas;
  required sequence<DOMString> gasUsedRatio;
  required DOMString oldestBlock;
  any reward;
};

dictionary TransactionReceipt {
  required DOMString transactionHash;
  required DOMString transactionIndex;
  required DOMString blockNumber;
  required DOMString blockHash;
  required DOMString cumulativeGasUsed;
  required DOMString gasUsed;
  // contractAddress can be null
  required any contractAddress;
  // TODO(bbondy): logs
  required DOMString logsBloom;
  required DOMString status;
};

dictionary EthGetLogsResult {
  required DOMString address;
  required DOMString blockHash;
  required DOMString blockNumber;
  required DOMString data;
  required DOMString logIndex;
  required boolean removed;
  required DOMString transactionHash;
  required DOMString transactionIndex;
  required sequence<DOMString> topics;
};

dictionary AnkrAssetBalance {
  required DOMString blockchain;
  required DOMString tokenName;
  required DOMString tokenSymbol;
  required DOMString tokenDecimals;
  required DOMString tokenType;
  DOMString contractAddress;
  required DOMString holderAddress;
  required DOMString balance;
  required DOMString balanceRawInteger;
  required DOMString balanceUsd;
  required DOMString tokenPrice;
  required DOMString thumbnail;
};

dictionary AnkrGetAccountBalancesResult {
  required DOMString totalBalanceUsd;
  required sequence<AnkrAssetBalance> assets;
};

// The `interface` and `partial interface Browser` below are required by
// `json_schema_compiler`, which doesn't support types-only WebIDL schemas yet
// (see the "shared types" TODO in `IDLSchema.process()` in
// `tools/json_schema_compiler/web_idl_schema.py`).
interface JsonRpcResponses {};

partial interface Browser {
  static attribute JsonRpcResponses jsonRpcResponses;
};
