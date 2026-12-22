// Copyright (c) 2023 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Schema types used by brave today feed.

// A dictionary with fields representing a feed item.
dictionary Item {
  // A url for the item.
  required DOMString url;

  // A string with a url for an image used for padding.
  required DOMString padded_img;

  // The id code for the publisher.
  required DOMString publisher_id;

  // The category the feed belongs to.
  required DOMString category;

  // The channels the feed belongs to. This supersedes the category.
  sequence<DOMString> channels;

  // The title of the feed.
  required DOMString title;

  // A description field for the feed item to be shown.
  required DOMString description;

  // The name of the publisher of the item.
  required DOMString publisher_name;

  // The score of the item. Should be logged when not present.
  double score;

  // The popularity of the item. Not present in older versions of the API.
  double pop_score;

  // A publish date/time string in the format YYYY-MM-DD HH:MM:SS.
  required DOMString publish_time;

  // The type of content of this feed.
  required DOMString content_type;

  // An id for the creative instance.
  DOMString creative_instance_id;

  // An offers category field.
  DOMString offers_category;
};

// The `interface` and `partial interface Browser` below are required by
// `json_schema_compiler`, which doesn't support types-only WebIDL schemas yet
// (see the "shared types" TODO in `IDLSchema.process()` in
// `tools/json_schema_compiler/web_idl_schema.py`).
[generate_error_messages, none_as_absent_optional]
interface CombinedFeed {};

partial interface Browser {
  static attribute CombinedFeed combinedFeed;
};
