/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

// Schema for the polkadot_substrate_rpc.
dictionary Error {
  required long code;
  DOMString message;
};

dictionary PolkadotSystemChainResponse {
  required DOMString jsonrpc;
  required long id;
  DOMString result;
  Error error;
};

// any[] => sequence<sequence<DOMString>>
// See https://github.com/w3f/PSPs/blob/master/PSPs/drafts/psp-6.md#11111-state_querystorage
// for more information on the shape of this JSON.
dictionary AccountInfo {
  required DOMString block;
  required sequence<any> changes;
};

dictionary PolkadotAccountBalanceResponse {
  required DOMString jsonrpc;
  required long id;
  sequence<AccountInfo> result;
  Error error;
};

dictionary PolkadotAssetAccountBalanceResponse {
  required DOMString jsonrpc;
  required long id;
  sequence<AccountInfo> result;
  Error error;
};

dictionary PolkadotFinalizedHead {
  required DOMString jsonrpc;
  required long id;
  DOMString result;
  Error error;
};

// chain_getHeader's RPC structure is described here:
// https://github.com/w3f/PSPs/blob/b6d570173146e7a012cf43d270177e02ed886e2e/PSPs/drafts/psp-6.md#192-chain_getheader
// TODO(https://github.com/brave/brave-browser/issues/52318): this method needs to be updated to make `parentHash` optional

dictionary ChainHeaderDigest {
  required sequence<DOMString> logs;
};

dictionary ChainHeader {
  // The hex-encoded hash of the parent block's header.
  required DOMString parentHash;

  // The number of the block in the current chain.
  required DOMString number;

  required DOMString stateRoot;
  required DOMString extrinsicsRoot;
  required ChainHeaderDigest digest;
};

dictionary PolkadotChainHeader {
  required DOMString jsonrpc;
  required long id;
  ChainHeader result;
  Error error;
};

dictionary ChainBlockData {
  required sequence<DOMString> extrinsics;
  required ChainHeader header;
};

dictionary ChainBlock {
  required ChainBlockData block;
  any justification;
};

dictionary PolkadotBlock {
  required DOMString jsonrpc;
  required long id;
  ChainBlock result;
  Error error;
};

// chain_getBlockHash's RPC structure is described here:
// https://github.com/w3f/PSPs/blob/b6d570173146e7a012cf43d270177e02ed886e2e/PSPs/drafts/psp-6.md#194-chain_getblockhash

dictionary PolkadotBlockHash {
  required DOMString jsonrpc;
  required long id;

  // A hex string containing the block's hash.
  DOMString result;

  Error error;
};

dictionary RuntimeVersion {
  // The current version of the running chain specification.
  required long specVersion;

  // The current version of the transaction format.
  required long transactionVersion;
};

// state_getRuntimeVersion's RPC structure is described here:
// https://github.com/w3f/PSPs/blob/b6d570173146e7a012cf43d270177e02ed886e2e/PSPs/drafts/psp-6.md#11110-state_getruntimeversion
//
// But it's not _quite_ accurate. Modern versions properly include the transactionVersion as well.
// See also:
// https://spec.polkadot.network/chap-runtime-api#defn-rt-core-version

dictionary PolkadotRuntimeVersion {
  required DOMString jsonrpc;
  required long id;

  RuntimeVersion result;
  Error error;
};

// state_getMetadata's RPC structure is described here:
// https://github.com/w3f/PSPs/blob/b6d570173146e7a012cf43d270177e02ed886e2e/PSPs/drafts/psp-6.md#1119-state_getmetadata
//
// The result is a hex-encoded SCALE metadata blob.
dictionary PolkadotMetadataResponse {
  required DOMString jsonrpc;
  required long id;

  DOMString result;
  Error error;
};

// system_properties' RPC structure is described here:
// https://github.com/w3f/PSPs/blob/b6d570173146e7a012cf43d270177e02ed886e2e/PSPs/drafts/psp-6.md#156-system_properties
//
// Chains return either a single u32/string or an array.
dictionary SystemProperties {
  long ss58Format;
  required (long or sequence<long>) tokenDecimals;
  required (DOMString or sequence<DOMString>) tokenSymbol;
};

dictionary PolkadotSystemProperties {
  required DOMString jsonrpc;
  required long id;

  SystemProperties result;
  Error error;
};

// author_submitExtrinsic's RPC structure is described here:
// https://github.com/w3f/PSPs/blob/b6d570173146e7a012cf43d270177e02ed886e2e/PSPs/drafts/psp-6.md#182-author_submitextrinsic

dictionary PolkadotSubmitExtrinsic {
  required DOMString jsonrpc;
  required long id;

  DOMString result;
  Error error;
};

// We're not using the formal RPC call but instead the raw TransactionPaymentApi's query_info method which is defined here:
// https://github.com/polkadot-js/api/blob/eb34741c871ca8d029a9706ae989ba8ce865db0f/packages/types-support/src/metadata/v15/polkadot-json.json#L9167-L9170
//
// We receive a hex string containing all the information we need to construct what we'd normally get from payment_queryInfo defined here:
// https://github.com/w3f/PSPs/blob/b6d570173146e7a012cf43d270177e02ed886e2e/PSPs/drafts/psp-6.md#1142-payment_queryinfo
//
// but without the `partialFee` having a string representation.
// The PSP docs are incorrect in that the return a U128. Actual RPC nodes return:
// {"jsonrpc":"2.0","id":10,"result":{"weight":{"ref_time":497036000,"proof_size":10779},"class":"normal","partialFee":"15937408476"}}

dictionary PolkadotPaymentInfo {
  required DOMString jsonrpc;
  required long id;

  DOMString result;
  Error error;
};

dictionary PolkadotEvents {
  required DOMString jsonrpc;
  required long id;

  DOMString result;
  Error error;
};

// The `interface` and `partial interface Browser` below are required by
// `json_schema_compiler`, which doesn't support types-only WebIDL schemas yet
// (see the "shared types" TODO in `IDLSchema.process()` in
// `tools/json_schema_compiler/web_idl_schema.py`).
[none_as_absent_optional]
interface PolkadotSubstrateRpcResponses {};

partial interface Browser {
  static attribute PolkadotSubstrateRpcResponses polkadotSubstrateRpcResponses;
};
