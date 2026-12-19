/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

// Schemas for JSON bodies used by test endpoints.
dictionary JSONNonEmptyRequestBody {
  required DOMString request;
};

dictionary JSONEmptyRequestBody {};

dictionary JSONSuccessBody {
  required DOMString success;
};

dictionary JSONErrorBody {
  required DOMString error;
};

interface EndpointClient {};

partial interface Browser {
  static attribute EndpointClient endpointClient;
};
