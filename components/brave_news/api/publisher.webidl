// Copyright (c) 2023 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Schema types used by brave today feed.

// A dictionary with locale data
dictionary Locale {
  // The locale string
  required DOMString locale;

  // A list of channels
  required sequence<DOMString> channels;

  // The rank of the locale
  long rank;
};

// A dictionary with fields representing a publisher.
dictionary Publisher {
  // If the publisher is enabled. Brave today defaults it to true.
  boolean enabled;

  // the publishers name.
  required DOMString publisher_name;

  // The category the publisher belongs to.
  required DOMString category;

  // News publisher site url.
  required DOMString site_url;

  // News publisher feed url.
  required DOMString feed_url;

  // The favicon url for the publisher.
  DOMString favicon_url;

  // The cover image url for the publisher.
  DOMString cover_url;

  // Hex colour code for the background
  DOMString background_color;

  // The publisher's id.
  required DOMString publisher_id;

  // A list of locales.
  sequence<Locale> locales;
};

// The `interface` and `partial interface Browser` below are required by
// `json_schema_compiler`, which doesn't support types-only WebIDL schemas yet
// (see the "shared types" TODO in `IDLSchema.process()` in
// `tools/json_schema_compiler/web_idl_schema.py`).
[generate_error_messages, none_as_absent_optional]
interface Feed {};

partial interface Browser {
  static attribute Feed feed;
};
