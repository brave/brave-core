/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

// IDL definitions for message requests.
dictionary CowSwapOrder {
  required DOMString appData;
  required DOMString buyAmount;
  required DOMString buyToken;
  required DOMString feeAmount;
  required DOMString kind;
  required boolean partiallyFillable;
  required DOMString receiver;
  required DOMString sellAmount;
  required DOMString sellToken;
  required DOMString validTo;
};

// The `interface` and `partial interface Browser` below are required by
// `json_schema_compiler`, which doesn't support types-only WebIDL schemas yet
// (see the "shared types" TODO in `IDLSchema.process()` in
// `tools/json_schema_compiler/web_idl_schema.py`).
interface EthRequests {};

partial interface Browser {
  static attribute EthRequests ethRequests;
};
