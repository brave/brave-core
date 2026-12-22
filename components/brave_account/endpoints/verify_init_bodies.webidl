/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

// Schema for the POST /v2/verify/init request and response.
dictionary VerifyInitRequestBody {
  required DOMString email;
  required DOMString intent;
  required DOMString locale;
  required DOMString service;
};

dictionary VerifyInitSuccessBody {
  required DOMString verificationToken;
};

// The `interface` and `partial interface Browser` below are required by
// `json_schema_compiler`, which doesn't support types-only WebIDL schemas yet
// (see the "shared types" TODO in `IDLSchema.process()` in
// `tools/json_schema_compiler/web_idl_schema.py`).
interface Endpoints {};

partial interface Browser {
  static attribute Endpoints endpoints;
};
