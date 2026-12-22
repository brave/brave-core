/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

// Schema for the GET /v2/auth/validate response.
dictionary AuthValidateSuccessBody {
  required DOMString email;
};

interface Endpoints {};

partial interface Browser {
  static attribute Endpoints endpoints;
};
