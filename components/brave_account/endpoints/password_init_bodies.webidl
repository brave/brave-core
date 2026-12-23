/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

// Schema for the POST /v2/accounts/password/init request and response.
dictionary PasswordInitRequestBody {
  required DOMString blindedMessage;
  DOMString newAccountEmail;
  required boolean serializeResponse;
};

dictionary PasswordInitSuccessBody {
  required DOMString serializedResponse;
  DOMString verificationToken;
};

// The `interface` and `partial interface Browser` below are required by
// `json_schema_compiler`, which doesn't support types-only WebIDL schemas yet
// (see the "shared types" TODO in `IDLSchema.process()` in
// `tools/json_schema_compiler/web_idl_schema.py`).
interface Endpoints {};

partial interface Browser {
  static attribute Endpoints endpoints;
};
