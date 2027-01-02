// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Email Aliases - aliases management JSON types
// Base URL: https://aliases.bravesoftware.com/manage

// Response of POST /manage (generate alias)
// Expected when alias is successfully created.
dictionary GenerateAliasResponse {
  // e.g., "created"
  required DOMString message;
  // Newly created alias email address
  required DOMString alias;
};

// Request body for PUT /manage request (create or update alias metadata)
dictionary UpdateAliasRequest {
  // Alias email address to create/update
  required DOMString alias;
  // e.g., "active"
  required DOMString status;
};

// Request body for DELETE /manage (delete alias)
dictionary DeleteAliasRequest {
  // Alias email address to delete
  required DOMString alias;
};

// Response of PUT or DELETE /manage (created, updated, or deleted)
dictionary AliasEditedResponse {
  // e.g., "updated", "deleted"
  required DOMString message;
};

// Alias items found in response  GET /manage?status=active
dictionary AliasListEntry {
  // Primary account email (destination for forwarded mail)
  required DOMString email;
  // Alias email address
  required DOMString alias;
  // Date when alias was created
  required DOMString created_at;
  // Date when alias was last used
  required DOMString last_used;
  // Status of alias
  required DOMString status;
};

dictionary AliasesAccountInfo {
  required long max_aliases_count;
};

// Response to GET /manage?status=active (alias list result)
dictionary AliasListResponse {
  required AliasesAccountInfo info;

  // Array of AliasListEntry objects.
  required sequence<AliasListEntry> result;
};

//Error messages returned by Email Aliases backend
dictionary ErrorMessage {
  required DOMString message;
};

// The `interface` and `partial interface Browser` below are required by
// `json_schema_compiler`, which doesn't support types-only WebIDL schemas yet
// (see the "shared types" TODO in `IDLSchema.process()` in
// `tools/json_schema_compiler/web_idl_schema.py`).
interface EmailAliases {};

partial interface Browser {
  static attribute EmailAliases emailAliases;
};
