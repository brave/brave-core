// Copyright (c) 2023 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Definitions for results from the Brave News topics API

// A dictionary with fields representing an article in a topic.
dictionary TopicArticle {
  required long topic_index;

  required DOMString title;
  DOMString description;
  required DOMString url;
  DOMString img;
  required DOMString publisher_name;
  required double score;
  required double publish_time;
  required DOMString category;
  required DOMString origin;
};

// A dictionary with fields representing a topic.
dictionary Topic {
  required long topic_index;

  required DOMString title;
  required DOMString claude_title;
  required DOMString claude_title_short;
  required DOMString most_popular_query;
  required sequence<DOMString> queries;

  required double timestamp;

  required double overall_score;
  required double breaking_score;
};

// The `interface` and `partial interface Browser` below are required by
// `json_schema_compiler`, which doesn't support types-only WebIDL schemas yet
// (see the "shared types" TODO in `IDLSchema.process()` in
// `tools/json_schema_compiler/web_idl_schema.py`).
[generate_error_messages, none_as_absent_optional]
interface Topics {};

partial interface Browser {
  static attribute Topics topics;
};
