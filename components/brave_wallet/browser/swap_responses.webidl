/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

// Schema for Swap responses.
dictionary ZeroExFee {
  required DOMString amount;
  required DOMString token;
  required DOMString type;
};

dictionary ZeroExFees {
  // nullable field that maps to ZeroExFee
  required any zeroExFee;
};

dictionary ZeroExTransaction {
  required DOMString to;
  required DOMString data;
  required DOMString gas;
  required DOMString gasPrice;
  required DOMString value;
};

dictionary ZeroExRouteFill {
  required DOMString from;
  required DOMString to;
  required DOMString source;
  required DOMString proportionBps;
};

dictionary ZeroExRoute {
  required sequence<ZeroExRouteFill> fills;
};

dictionary ZeroExQuoteResponse {
  DOMString blockNumber;
  DOMString buyAmount;
  DOMString buyToken;
  ZeroExFees fees;
  DOMString gas;
  DOMString gasPrice;
  required boolean liquidityAvailable;
  DOMString minBuyAmount;
  ZeroExRoute route;
  DOMString sellAmount;
  DOMString sellToken;
  DOMString totalNetworkFee;
};

dictionary ZeroExTransactionResponse {
  required ZeroExTransaction transaction;
};

dictionary ZeroExErrorResponse {
  required DOMString name;
  required DOMString message;
};

dictionary JupiterPlatformFee {
  required DOMString amount;
  required DOMString feeBps;
};

dictionary JupiterSwapInfo {
  required DOMString ammKey;
  required DOMString _label;
  required DOMString inputMint;
  required DOMString outputMint;
  required DOMString inAmount;
  required DOMString outAmount;
  DOMString feeAmount;
  DOMString feeMint;
};

dictionary JupiterRouteStep {
  required JupiterSwapInfo swapInfo;
  required DOMString percent;
};

dictionary JupiterQuoteResponse {
  required DOMString inputMint;
  required DOMString inAmount;
  required DOMString outputMint;
  required DOMString outAmount;
  required DOMString otherAmountThreshold;
  required DOMString swapMode;
  required DOMString slippageBps;
  // nullable
  required any platformFee;
  required DOMString priceImpactPct;
  required sequence<JupiterRouteStep> routePlan;
};

dictionary JupiterSwapTransactions {
  required DOMString swapTransaction;
};

dictionary JupiterErrorResponse {
  required DOMString statusCode;
  required DOMString error;
  required DOMString message;
};

// Gate3 swap response types

enum Gate3Provider {
  "AUTO",
  "NEAR_INTENTS",
  "ZERO_EX",
  "JUPITER",
  "LIFI",
  "SQUID"
};

dictionary Gate3ChainSpec {
  required DOMString coin;
  required DOMString chainId;
};

dictionary Gate3SwapEvmTransactionParams {
  required Gate3ChainSpec chain;
  required DOMString from;
  required DOMString to;
  required DOMString value;
  required DOMString data;
  required DOMString gasLimit;

  required any gasPrice;
};

dictionary Gate3SwapSolanaTransactionParams {
  required Gate3ChainSpec chain;
  required DOMString from;
  required DOMString to;
  required DOMString lamports;

  required any splTokenMint;
  required any splTokenAmount;
  required any decimals;

  required any versionedTransaction;

  required any computeUnitLimit;
  required any computeUnitPrice;
};

dictionary Gate3SwapBitcoinTransactionParams {
  required Gate3ChainSpec chain;
  required DOMString to;
  required DOMString value;
  required DOMString refundTo;
};

dictionary Gate3SwapCardanoTransactionParams {
  required Gate3ChainSpec chain;
  required DOMString to;
  required DOMString value;
  required DOMString refundTo;
};

dictionary Gate3SwapZCashTransactionParams {
  required Gate3ChainSpec chain;
  required DOMString to;
  required DOMString value;
  required DOMString refundTo;
};

dictionary Gate3SwapTool {
  required DOMString name;
  required any logo;
};

dictionary Gate3SwapStepToken {
  required DOMString coin;
  required DOMString chainId;
  required any contractAddress;
  required DOMString symbol;
  // DOMString decimals;  // Unused in parsing; kept for reference.
  required any logo;
};

dictionary Gate3SwapRouteStep {
  required Gate3SwapStepToken sourceToken;
  required DOMString sourceAmount;

  required Gate3SwapStepToken destinationToken;
  required DOMString destinationAmount;

  required Gate3SwapTool tool;
  required DOMString percent;
};

dictionary Gate3SwapNetworkFee {
  required DOMString amount;
  required DOMString decimals;
  required DOMString symbol;
};

dictionary Gate3SwapRoute {
  required DOMString id;
  required Gate3Provider provider;

  required sequence<Gate3SwapRouteStep> steps;

  required DOMString sourceAmount;
  required DOMString destinationAmount;
  required DOMString destinationAmountMin;

  required any estimatedTime;
  required any priceImpact;

  required any networkFee;
  required boolean gasless;

  required any depositAddress;
  required any depositMemo;
  required any expiresAt;
  required DOMString slippagePercentage;

  // Nullable union field of the following structs:
  //  - Gate3SwapEvmTransactionParams
  //  - Gate3SwapSolanaTransactionParams
  //  - Gate3SwapBitcoinTransactionParams
  //  - Gate3SwapCardanoTransactionParams
  //  - Gate3SwapZCashTransactionParams
  //
  // Schema:
  //  {
  //    evm: Gate3SwapEvmTransactionParams  or null
  //    solana: Gate3SwapSolanaTransactionParams or null
  //    bitcoin: Gate3SwapBitcoinTransactionParams or null
  //    cardano: Gate3SwapCardanoTransactionParams or null
  //    zcash: Gate3SwapZCashTransactionParams or null
  //  }
  required any transactionParams;

  // Provider-specific requirements
  required boolean requiresTokenAllowance;
  required boolean requiresFirmRoute;
};

dictionary Gate3Quote {
  required sequence<Gate3SwapRoute> routes;
};

enum Gate3StatusCode {
  "PENDING",
  "PROCESSING",
  "SUCCESS",
  "FAILED",
  "REFUNDED"
};

dictionary Gate3StatusResponse {
  required Gate3StatusCode status;
  required DOMString internalStatus;
  required DOMString explorerUrl;
};

enum Gate3ErrorKind {
  "INSUFFICIENT_LIQUIDITY",
  "AMOUNT_TOO_LOW",
  "UNSUPPORTED_NETWORK",
  "UNSUPPORTED_TOKENS",
  "INVALID_REQUEST",
  "UNKNOWN"
};

dictionary Gate3Error {
  required DOMString message;
  required Gate3ErrorKind kind;
};

// The `interface` and `partial interface Browser` below are required by
// `json_schema_compiler`, which doesn't support types-only WebIDL schemas yet
// (see the "shared types" TODO in `IDLSchema.process()` in
// `tools/json_schema_compiler/web_idl_schema.py`).
interface SwapResponses {};

partial interface Browser {
  static attribute SwapResponses swapResponses;
};
