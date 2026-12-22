/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

// Schema for the POST /v2/verify/complete request and response.
dictionary VerifyCompleteRequestBody {
  required DOMString code;
};

dictionary VerifyCompleteSuccessBody {
  // either DOMString, or null, but must always be present
  required any authToken;
  required DOMString email;
};

interface Endpoints {};

partial interface Browser {
  static attribute Endpoints endpoints;
};
