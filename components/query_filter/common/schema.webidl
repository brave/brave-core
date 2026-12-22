/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

// Schema for the query filter, processed by the JSON compiler. Keep in sync with
// adblock-lists/brave-lists/query-filter.json.
// Please ensure any changes here are also reflected in the remote list, and vice versa.
// Also note that, when you add new attributes to this schema, older clients will ignore the newer attributes.

// The main rule object containing the various attributes needed to make a decision on filtering out a URL query parameter.
dictionary Rule {
  // The list of domains (wildcard supported) to consider to remove the query params |params|.
  required sequence<DOMString> include;
  // The list of domains (wildcard supported) on which NOT to exclude the query params |params|.
  required sequence<DOMString> exclude;
  // The list of query parameters which are subjected to query filtering.
  required sequence<DOMString> params;
};

// The `interface` and `partial interface Browser` below are required by
// `json_schema_compiler`, which doesn't support types-only WebIDL schemas yet
// (see the "shared types" TODO in `IDLSchema.process()` in
// `tools/json_schema_compiler/web_idl_schema.py`).
[generate_error_messages]
interface Schema {};

partial interface Browser {
  static attribute Schema schema;
};
