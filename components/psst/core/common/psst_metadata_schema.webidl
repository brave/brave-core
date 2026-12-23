/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

// Schema for Brave PSST metadata.

// Represents the behavior type based on user consent decision
enum ConsentStatus {
  "kAsk",
  "kAllow",
  "kBlock"
};

// Metadata for Psst flow
dictionary PsstWebsiteSettings {
  // User consent decision
  required ConsentStatus consent_status;
  // Actual script version
  required long script_version;
  // Signed user identifier
  required DOMString user_id;
  // List of UIDs to which the user has applied privacy settings
  required sequence<DOMString> uids_to_perform;
};

// Psst metadata with additional diagnostic details
dictionary PsstWebsiteSettingsExtended {
  required long infobar_shown_counter;
  required long infobar_decline_counter;
  required long infobar_review_sugg_counter;
  required sequence<PsstWebsiteSettings> website_settings;
};

// The `interface` and `partial interface Browser` below are required by
// `json_schema_compiler`, which doesn't support types-only WebIDL schemas yet
// (see the "shared types" TODO in `IDLSchema.process()` in
// `tools/json_schema_compiler/web_idl_schema.py`).
interface Psst {};

partial interface Browser {
  static attribute Psst psst;
};
